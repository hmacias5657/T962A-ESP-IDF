#include "BresenhamPID.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cmath>
#include <inttypes.h>

static const char* TAG = "BresenhamPID";

static const float D_FILTER_ALPHA = 0.3f;

// Guards the stop latch, the duties and the SSR pins. The zero-crossing interrupt and the
// two tasks run on different cores, so a flag alone could still let a pin be set after a stop.
static portMUX_TYPE s_outputLock = portMUX_INITIALIZER_UNLOCKED;

volatile bool BresenhamPID::_estopped = false;
volatile uint32_t BresenhamPID::_stopCount = 0;
volatile uint32_t BresenhamPID::_zcTotal = 0;
volatile int BresenhamPID::_heaterOnCycles = 0;
volatile int BresenhamPID::_coolingOnCycles = 0;
bool BresenhamPID::_secondHalf = false;
bool BresenhamPID::_heaterPulse = false;
bool BresenhamPID::_coolingPulse = false;
int BresenhamPID::_heaterAcc = 0;
int BresenhamPID::_coolingAcc = 0;
volatile bool BresenhamPID::_measureDone = false;
volatile uint32_t BresenhamPID::_measuredHalfCycleUs = ZC_HALF_CYCLE_US_DEFAULT;
volatile int BresenhamPID::_measureCount = 0;
volatile int64_t BresenhamPID::_measureFirstTime = 0;

BresenhamPID::BresenhamPID()
    : _kp(0.0f),
      _ki(0.0f),
      _kd(0.0f),
      _ckp(0.0f),
      _setpoint(0.0f),
      _integral(0.0f),
      _prevInput(0.0f),
      _prevSetpoint(0.0f),
      _hasPrev(false),
      _heaterOutput(0.0f),
      _coolingOutput(0.0f),
      _feedforward(0.0f),
      _dFiltered(0.0f) {}

void BresenhamPID::init() {
    // Set the level first, so that the pins are low from the moment they become outputs
    gpio_set_level(PIN_SSR_GATE, 0);
    gpio_set_level(PIN_COOLING_FAN_SSR, 0);
    gpio_config_t ssr_io = {
        .pin_bit_mask = (1ULL << PIN_SSR_GATE) | (1ULL << PIN_COOLING_FAN_SSR),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&ssr_io);

    gpio_config_t zc_io = {
        .pin_bit_mask = (1ULL << PIN_ZC_INTERRUPT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_POSEDGE,
    };
    gpio_config(&zc_io);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(PIN_ZC_INTERRUPT, handleZeroCrossing, nullptr);

    gpio_config_t stop_io = {
        .pin_bit_mask = (1ULL << PIN_ESTOP),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE, // not available on this pin
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_POSEDGE,
    };
    gpio_config(&stop_io);
    gpio_isr_handler_add(PIN_ESTOP, handleStopButton, nullptr);
    // A button that is already pressed gives no edge
    if (isStopButtonOpen())
        emergencyStop();
}

void BresenhamPID::setGains(const PidGains& gains) {
    _kp = gains.kp;
    _ki = gains.ki;
    _kd = gains.kd;
}

void BresenhamPID::setCoolingGains(const PidGains& gains) {
    _ckp = gains.kp; // proportional only, see compute()
}

void BresenhamPID::setSetpoint(float setpoint) {
    _setpoint = setpoint;
}

float BresenhamPID::compute(float input, float dt, bool allowHeating, bool allowCooling) {
    if (_estopped)
        return 0.0f;

    const float error = _setpoint - input;

    // Rate of change of the error. A setpoint step, such as the start of a bake, is left out so
    // that it does not cause a jump in power; a ramp counts.
    float errorRate = 0.0f;
    if (_hasPrev) {
        float setpointRate = (_setpoint - _prevSetpoint) / dt;
        if (fabsf(setpointRate) > MAX_SETPOINT_RATE)
            setpointRate = 0.0f;
        errorRate = setpointRate - (input - _prevInput) / dt;
    }
    _prevInput = input;
    _prevSetpoint = _setpoint;
    _hasPrev = true;
    _dFiltered = D_FILTER_ALPHA * errorRate + (1.0f - D_FILTER_ALPHA) * _dFiltered;

    const float pd = (_kp * error + _kd * _dFiltered) * 0.01f + _feedforward;

    // Integrate only while the heater can respond. Otherwise the integral would grow during a
    // long heat-up and cause a large overshoot.
    const float step = _ki * error * dt * 0.01f;
    const float demand = pd + _integral;
    const bool saturated = (demand >= 1.0f && step > 0.0f) || (demand <= 0.0f && step < 0.0f);
    if (allowHeating && !saturated)
        _integral = fmaxf(-1.0f, fminf(1.0f, _integral + step));

    const float excess = -error - COOLING_DEADBAND_C;
    float heater = fmaxf(0.0f, fminf(1.0f, pd + _integral));
    if (!allowHeating || excess > 0.0f)
        heater = 0.0f;

    // Cooling is proportional only: the integral belongs to heating, and after a long heat-up it
    // would hold the fan off.
    const float cooling = allowCooling ? fmaxf(0.0f, fminf(1.0f, _ckp * excess * 0.01f)) : 0.0f;

    // The stop may have been triggered on the other core since the check above.
    const bool applied = applyDuties(heater, cooling);
    _heaterOutput = applied ? heater : 0.0f;
    _coolingOutput = applied ? cooling : 0.0f;
    return _heaterOutput;
}

void BresenhamPID::setFeedforward(float ff) {
    _feedforward = ff;
    if (_feedforward < 0.0f)
        _feedforward = 0.0f;
    if (_feedforward > FF_CAP_PCT)
        _feedforward = FF_CAP_PCT;
}

void BresenhamPID::setRawHeaterPower(float power) {
    power = fmaxf(0.0f, fminf(1.0f, power));
    bool applied = applyDuties(power, 0.0f);
    _heaterOutput = applied ? power : 0.0f;
    _coolingOutput = 0.0f;
}

void BresenhamPID::setRawCoolingPower(float power) {
    power = fmaxf(0.0f, fminf(1.0f, power));
    bool applied = applyDuties(0.0f, power);
    _heaterOutput = 0.0f;
    _coolingOutput = applied ? power : 0.0f;
}

float BresenhamPID::getOutput() const {
    return _heaterOutput;
}
float BresenhamPID::getCoolingOutput() const {
    return _coolingOutput;
}

void BresenhamPID::emergencyStop() {
    portENTER_CRITICAL(&s_outputLock);
    stopLocked();
    portEXIT_CRITICAL(&s_outputLock);
    ESP_LOGW(TAG, "EMERGENCY STOP ACTIVATED");
}

void IRAM_ATTR BresenhamPID::stopLocked() {
    _estopped = true;
    _stopCount = _stopCount + 1;
    forceOutputsOffLocked();
}

bool IRAM_ATTR BresenhamPID::isStopButtonOpen() {
    return gpio_get_level(PIN_ESTOP) != 0;
}

// Acts at once, without waiting for a task
void IRAM_ATTR BresenhamPID::handleStopButton(void* arg) {
    (void)arg;
    if (!isStopButtonOpen())
        return; // interference shorter than the time to get here
    portENTER_CRITICAL_ISR(&s_outputLock);
    stopLocked();
    portEXIT_CRITICAL_ISR(&s_outputLock);
}

bool BresenhamPID::clearEmergencyStop(uint32_t acknowledgedCount) {
    portENTER_CRITICAL(&s_outputLock);
    forceOutputsOffLocked();
    const bool accepted = acknowledgedCount == _stopCount && !isStopButtonOpen();
    if (accepted)
        _estopped = false;
    portEXIT_CRITICAL(&s_outputLock);
    return accepted;
}

uint32_t BresenhamPID::stopCount() {
    return _stopCount;
}

bool BresenhamPID::isEstopped() {
    return _estopped;
}

void BresenhamPID::outputsOff() {
    portENTER_CRITICAL(&s_outputLock);
    forceOutputsOffLocked();
    portEXIT_CRITICAL(&s_outputLock);
}

void BresenhamPID::reset() {
    outputsOff();
    _integral = 0.0f;
    _hasPrev = false;
    _dFiltered = 0.0f;
    _heaterOutput = 0.0f;
    _coolingOutput = 0.0f;
    _feedforward = 0.0f;
}

float BresenhamPID::getIntegral() const {
    return _integral;
}

uint32_t IRAM_ATTR BresenhamPID::halfCycleFromPulses(int64_t elapsedUs, int pulses) {
    if (pulses < 2)
        return 0;
    const uint32_t us = (uint32_t)(elapsedUs / (pulses - 1)); // n pulses span n-1 half-cycles
    return (us >= ZC_HALF_CYCLE_US_MIN && us <= ZC_HALF_CYCLE_US_MAX) ? us : 0;
}

void IRAM_ATTR BresenhamPID::handleZeroCrossing(void* arg) {
    (void)arg;
    if (!_measureDone) {
        int64_t now = esp_timer_get_time();
        if (_measureCount == 0) {
            _measureFirstTime = now;
        }
        int mc = _measureCount + 1;
        _measureCount = mc;
        if (mc >= ZC_MEASURE_SAMPLES) {
            int64_t elapsed = now - _measureFirstTime;
            _measuredHalfCycleUs = halfCycleFromPulses(elapsed, mc);
            _measureDone = true;
        }
    }
    portENTER_CRITICAL_ISR(&s_outputLock);
    _zcTotal = _zcTotal + 1;
    // Switch in full mains cycles, so that the load draws no direct current
    if (!_secondHalf) {
        _heaterPulse = nextPulse(_heaterAcc, _heaterOnCycles);
        _coolingPulse = nextPulse(_coolingAcc, _coolingOnCycles);
    }
    _secondHalf = !_secondHalf;
    bool heaterOn = !_estopped && _heaterPulse;
    bool coolingOn = !_estopped && _coolingPulse;
    gpio_set_level(PIN_SSR_GATE, heaterOn ? 1 : 0);
    gpio_set_level(PIN_COOLING_FAN_SSR, coolingOn ? 1 : 0);
    portEXIT_CRITICAL_ISR(&s_outputLock);
}

// Spreads the pulses evenly: true for duty out of every BRESENHAM_CYCLES calls
bool IRAM_ATTR BresenhamPID::nextPulse(int& acc, int duty) {
    acc += duty;
    if (acc < BRESENHAM_CYCLES)
        return false;
    acc -= BRESENHAM_CYCLES;
    return true;
}

bool BresenhamPID::applyDuties(float heater, float cooling) {
    int heaterCycles = (int)(heater * BRESENHAM_CYCLES);
    int coolingCycles = (int)(cooling * BRESENHAM_CYCLES);

    portENTER_CRITICAL(&s_outputLock);
    bool allowed = !_estopped;
    _heaterOnCycles = allowed ? heaterCycles : 0;
    _coolingOnCycles = allowed ? coolingCycles : 0;
    portEXIT_CRITICAL(&s_outputLock);
    return allowed;
}

void IRAM_ATTR BresenhamPID::forceOutputsOffLocked() {
    _heaterOnCycles = 0;
    _coolingOnCycles = 0;
    _heaterPulse = false; // also ends a mains cycle that is half done
    _coolingPulse = false;
    _heaterAcc = 0;
    _coolingAcc = 0;
    gpio_set_level(PIN_SSR_GATE, 0);
    gpio_set_level(PIN_COOLING_FAN_SSR, 0);
}

void BresenhamPID::measureLineFrequency() {
    _measureCount = 0;
    _measureFirstTime = 0;
    _measureDone = false;
    TickType_t start = xTaskGetTickCount();
    while (!_measureDone) {
        if ((xTaskGetTickCount() - start) > pdMS_TO_TICKS(2000)) {
            ESP_LOGW(TAG, "ZC freq measurement timed out, using default %" PRIu32 " us",
                     (uint32_t)ZC_HALF_CYCLE_US_DEFAULT);
            _measuredHalfCycleUs = ZC_HALF_CYCLE_US_DEFAULT;
            _measureDone = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (_measuredHalfCycleUs == 0) {
        ESP_LOGW(TAG, "Mains frequency is not 50 or 60 Hz, using default %" PRIu32 " us",
                 (uint32_t)ZC_HALF_CYCLE_US_DEFAULT);
        _measuredHalfCycleUs = ZC_HALF_CYCLE_US_DEFAULT;
    }
    ESP_LOGI(TAG, "Line: %.1f Hz (half-cycle: %" PRIu32 " us)", getLineFrequency(),
             (uint32_t)_measuredHalfCycleUs);
}

uint32_t BresenhamPID::getHalfCycleUs() {
    if (!_measureDone || _measuredHalfCycleUs == 0)
        return ZC_HALF_CYCLE_US_DEFAULT;
    return _measuredHalfCycleUs;
}

float BresenhamPID::getLineFrequency() {
    uint32_t halfUs = getHalfCycleUs();
    return 1000000.0f / (2.0f * halfUs);
}

uint32_t BresenhamPID::getPidIntervalMs() {
    return (getHalfCycleUs() * BRESENHAM_CYCLES) / 1000;
}

uint32_t BresenhamPID::getZeroCrossCount() {
    return _zcTotal;
}

float BresenhamPID::getHeaterDuty() {
    return (float)_heaterOnCycles / BRESENHAM_CYCLES;
}
