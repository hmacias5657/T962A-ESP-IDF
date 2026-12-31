#pragma once
// Simulated oven for testing the real controller, profile and pulse code together.
// The values are typical for a small infrared oven, not measured on a T962A.

#include <cmath>
#include <deque>
#include "driver/gpio.h"
#include "BresenhamPID.h"
#include "ProfileEngine.h"
#include "AITuner.h"
#include "SafetyMonitor.h"

struct OvenModel {
    float heatRate = 1.5f;    // °C/s at full power, without losses
    float maxTemp = 300.0f;   // steady temperature at full power
    float elementLag = 12.0f; // s, warm-up time of the heating elements
    float deadTime = 2.0f;    // s
    float sensorLag = 3.0f;   // s, thermocouple and filter
    float fanFactor = 3.0f;   // extra heat loss at full fan speed
};

struct SimResult {
    float peak = 0.0f;         // highest oven temperature
    float overshoot = -999.0f; // highest temperature above the setpoint, before cooldown
    float holdErrorMax = 0.0f; // largest error during the observed period
    float holdPowerSwing = 0.0f;
    float endTemp = 0.0f;
    float duration = 0.0f;
    StopReason stop = STOP_NONE;
    float profileTime = 0.0f;  // duration without waiting
    float timeNearPeak = 0.0f; // s within 5 °C of the peak setpoint
};

class OvenSim {
public:
    explicit OvenSim(const OvenModel& m, float start = 25.0f)
        : _m(m), _oven(start), _sensor(start) {}

    // Lets one control interval pass, with the power that the real interrupt switches
    void advance() {
        advance(BRESENHAM_CYCLES);
    }
    void advance(int halfCycles, bool mainsSignal = true, bool heaterStuck = false) {
        const float dt = BresenhamPID::getHalfCycleUs() * 1e-6f;
        for (int i = 0; i < halfCycles; i++) {
            if (mainsSignal)
                BresenhamPID::handleZeroCrossing(nullptr);
            const float heater = heaterStuck ? 1.0f : g_stubGpioLevel[PIN_SSR_GATE];
            const float fan = g_stubGpioLevel[PIN_COOLING_FAN_SSR];
            _element += (heater - _element) * dt / _m.elementLag;
            const float loss = _m.heatRate / (_m.maxTemp - 25.0f);
            _oven +=
                (_m.heatRate * _element - loss * (1.0f + _m.fanFactor * fan) * (_oven - 25.0f)) *
                dt;
            _delay.push_back(_oven);
            if (_delay.size() * dt > _m.deadTime) {
                _sensor += (_delay.front() - _sensor) * dt / _m.sensorLag;
                _delay.pop_front();
            }
        }
        time += dt * halfCycles;
    }
    float oven() const {
        return _oven;
    }
    float sensor() const {
        return _sensor;
    }
    float time = 0.0f;

private:
    OvenModel _m;
    float _oven, _sensor;
    float _element = 0.0f;
    std::deque<float> _delay;
};

// Runs a calibration the way OvenControl does
static inline CalibData runCalibration(const OvenModel& m, float peakTemp) {
    BresenhamPID pid;
    pid.reset();
    pid.clearEmergencyStop(pid.stopCount());
    OvenSim oven(m);
    CalibrationTest test;
    const uint32_t startMs = 5000000; // long after power-up
    test.start(peakTemp, startMs);
    while (!test.isDone() && oven.time < 2000.0f) {
        test.step(oven.sensor(), startMs + (uint32_t)(oven.time * 1000.0f));
        if (test.isCooling())
            pid.setRawCoolingPower(1.0f);
        else
            pid.setRawHeaterPower(test.isDone() ? 0.0f : 1.0f);
        oven.advance();
    }
    pid.reset();
    return test.data();
}

// Runs a recipe the way OvenControl does. Errors are recorded from observeFrom to
// observeTo seconds.
static inline SimResult runRecipe(const ReflowRecipe& r, const OvenModel& m, float observeFrom = 0,
                                  float observeTo = 0, const CalibData* calib = nullptr) {
    BresenhamPID pid;
    pid.reset();
    pid.clearEmergencyStop(pid.stopCount());
    ProfileEngine profile;
    profile.loadRecipe(r);
    OvenSim oven(m);
    AITuner tuner;
    SafetyMonitor safety;
    SimResult res;
    const bool isBake = r.rampTimeSec == 0;
    profile.start(0, isBake ? BAKE_MAX_WAIT_SEC : REFLOW_MAX_WAIT_SEC);
    float minPower = 1.0f, maxPower = 0.0f;
    const float dt = BresenhamPID::getPidIntervalMs() / 1000.0f;
    while (oven.time < 40000.0f) {
        profile.update((int64_t)(oven.time * 1e6f), oven.sensor());
        if (profile.waitedTooLong()) {
            res.stop = STOP_TOO_SLOW;
            break;
        }
        const uint32_t t = profile.elapsedSec();
        const float setpoint = profile.getSetpoint(t);
        const ReflowStage stage = profile.currentStage(oven.sensor());
        if (stage == STAGE_COMPLETE)
            break;
        TemperatureData temps = {};
        temps.tc1 = temps.tc2 = temps.avg = temps.maxTemp = oven.sensor();
        temps.overTemp = temps.maxTemp > OVERTEMP_C;
        res.stop = safety.update(
            temps, {true, (uint32_t)(oven.time * 1000.0f), BresenhamPID::getHeaterDuty(),
                    BresenhamPID::getZeroCrossCount() + 1});
        if (res.stop != STOP_NONE)
            break;
        const int zone = tuner.selectZone(stage);
        pid.setGains(r.heaterGains[zone]);
        pid.setCoolingGains(r.coolingGains[zone]);
        pid.setSetpoint(setpoint);
        const float ramp = profile.isWaiting() ? 0.0f : profile.getRampRate(t);
        pid.setFeedforward(calib ? AITuner::feedforward(*calib, ramp, setpoint) : 0.0f);
        const float power =
            pid.compute(oven.sensor(), dt, stage != STAGE_COOLDOWN, stage != STAGE_PREHEAT);
        res.peak = fmaxf(res.peak, oven.oven());
        if (stage != STAGE_COOLDOWN)
            res.overshoot = fmaxf(res.overshoot, oven.oven() - setpoint);
        if (oven.time >= observeFrom && oven.time <= observeTo) {
            res.holdErrorMax = fmaxf(res.holdErrorMax, fabsf(oven.oven() - setpoint));
            minPower = fminf(minPower, power);
            maxPower = fmaxf(maxPower, power);
            res.holdPowerSwing = maxPower - minPower;
        }
        if (oven.oven() > r.peakTemp - 5.0f)
            res.timeNearPeak += dt;
        oven.advance();
    }
    res.profileTime = (float)profile.elapsedSec();
    res.endTemp = oven.sensor();
    res.duration = oven.time; // also set when a safety check stops the run
    pid.reset();
    return res;
}
