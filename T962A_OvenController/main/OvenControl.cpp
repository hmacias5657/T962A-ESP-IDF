#include "OvenControl.h"
#include "esp_log.h"

static const char* TAG = "OvenControl";

bool OvenControl::isActive() const {
    return _status.state == OVEN_REFLOW || _status.state == OVEN_BAKE ||
           _status.state == OVEN_CALIBRATION;
}

void OvenControl::beginStopped(StopReason reason) {
    stop(reason);
}

// Turns everything off until the user acknowledges it
void OvenControl::stop(StopReason reason) {
    _pid.emergencyStop();
    _status.stopReason = reason;
    _status.state = OVEN_STOPPED;
    ESP_LOGE(TAG, "Stopped: %s, max=%.1f avg=%.1f delta=%.1f", stopReasonText(reason),
             _status.temps.maxTemp, _status.temps.avg, _status.temps.delta);
}

void OvenControl::handle(const OvenCommand& command, int64_t nowUs) {
    _status.commandsHandled++;
    switch (command.type) {
        case CMD_START_REFLOW:
            start(command, OVEN_REFLOW, nowUs);
            break;
        case CMD_START_BAKE:
            start(command, OVEN_BAKE, nowUs);
            break;
        case CMD_START_CALIBRATION:
            start(command, OVEN_CALIBRATION, nowUs);
            break;
        case CMD_FINISH:
            if (_status.state == OVEN_REFLOW || _status.state == OVEN_BAKE) {
                _profile.abort();
                _status.finishing = true;
            }
            break;
        case CMD_CANCEL_CALIBRATION:
            if (_status.state == OVEN_CALIBRATION) {
                _pid.reset();
                _status.state = OVEN_IDLE;
            }
            break;
        case CMD_ACKNOWLEDGE:
            if (_status.state != OVEN_STOPPED || !_safety.canAcknowledge())
                break;
            _pid.reset();
            // Fails if there was another stop after the one that the user saw, or if the E-STOP
            // button is still pressed
            if (_pid.clearEmergencyStop(command.stopCount)) {
                _status.stopReason = STOP_NONE;
                _status.state = OVEN_IDLE;
            }
            break;
        case CMD_SET_OFFSETS:
            for (int i = 0; i < 2; i++)
                _sensors.setCalibrationOffset(i, command.offsets[i]);
            break;
    }
}

// The only place that starts a run, so that every run begins with the same state
void OvenControl::start(const OvenCommand& command, OvenState state, int64_t nowUs) {
    if (_status.state != OVEN_IDLE || _pid.isEstopped() || !_safety.canStart()) {
        ESP_LOGW(TAG, "Start refused");
        return;
    }
    _recipe = command.recipe;
    clampRecipeTemps(_recipe);
    _recipeIndex = command.recipeIndex;
    _calib = command.calib;
    _pid.reset();
    _sensors.resetFilters();
    _status.telemetry = ThermalTelemetry();
    _status.finishing = false;
    _prevStage = STAGE_IDLE;
    _prevZone = -1;
    _tuner.resetMetrics(_metrics);
    if (state == OVEN_CALIBRATION) {
        _calibTest.start(_recipe.peakTemp, (uint32_t)(nowUs / 1000));
    } else {
        _profile.loadRecipe(_recipe);
        _profile.start(nowUs, state == OVEN_BAKE ? BAKE_MAX_WAIT_SEC : REFLOW_MAX_WAIT_SEC);
    }
    _sample = 0;
    _status.state = state;
}

void OvenControl::sample(int64_t nowUs) {
    const TemperatureData temps = _sensors.readSensors();
    _status.temps = temps;

    SafetyInputs in = {};
    in.active = isActive();
    in.nowMs = (uint32_t)(nowUs / 1000);
    in.heaterDuty = _pid.getHeaterDuty();
    in.mainsPulses = _pid.getZeroCrossCount();
    StopReason reason = _safety.update(temps, in);

    // The button blocks the outputs by itself, without this task. Its level is checked here too, in
    // case the interrupt was missed.
    _status.stopButtonOpen = _pid.isStopButtonOpen();
    const bool stoppedByButton = _pid.isEstopped() && _status.state != OVEN_STOPPED;
    if (reason == STOP_NONE && (_status.stopButtonOpen || stoppedByButton))
        reason = STOP_BUTTON;

    // Also reports a more serious problem found while already stopped, such as a heater that stays
    // on after the E-STOP.
    if (reason != STOP_NONE && (_status.state != OVEN_STOPPED || reason > _status.stopReason))
        stop(reason);

    if (!isActive()) {
        _pid.outputsOff();
        _sample = 0;
    } else {
        if (_sample == 0) {
            _status.telemetry.temps = temps;
            if (_status.state == OVEN_CALIBRATION)
                calibStep(temps, nowUs);
            else
                runStep(temps, nowUs);
            _status.controlSteps++;
        }
        _sample = (_sample + 1) % SAMPLES_PER_PID_INTERVAL;
    }

    _status.canAcknowledge = _safety.canAcknowledge();
    _status.startBlockedBy = _safety.startBlockedBy();
}

uint32_t OvenControl::samplePeriodMs() const {
    // Split the interval so that the rounded sample periods add up to exactly one interval
    const uint32_t total = _pid.getPidIntervalMs();
    const uint32_t n = SAMPLES_PER_PID_INTERVAL;
    return total * (_sample + 1) / n - total * _sample / n;
}

// One control step of a calibration test
void OvenControl::calibStep(const TemperatureData& temps, int64_t nowUs) {
    _calibTest.step(temps.avg, (uint32_t)(nowUs / 1000));

    const bool done = _calibTest.isDone();
    const bool cooling = _calibTest.isCooling();
    if (done) {
        _pid.reset();
    } else if (cooling) {
        _pid.setRawCoolingPower(1.0f);
    } else {
        _pid.setRawHeaterPower(1.0f);
    }

    ThermalTelemetry& t = _status.telemetry;
    t.elapsedSec = _calibTest.elapsedSec();
    t.stage = done ? STAGE_COMPLETE : cooling ? STAGE_COOLDOWN : STAGE_PREHEAT;
    t.heaterPower = _pid.getOutput();
    t.coolingPower = _pid.getCoolingOutput();
    t.setpoint = _recipe.peakTemp;
    t.actualTemp = temps.avg;
    _status.calibCooling = cooling;
    _status.calibBand = _calibTest.band();
    _status.calibRate = _calibTest.currentRate();
    _status.calibData = _calibTest.data();

    if (done) {
        _status.result.calibration = true;
        _status.result.recipeIndex = _recipeIndex;
        _status.result.tuned = false;
        _status.result.calib = _calibTest.data();
        _status.result.count++;
        _status.state = OVEN_IDLE;
        ESP_LOGI(TAG, "Calibration done");
    }
}

// Judges the completed stage. Cooldown does not use the heater, so there is nothing to tune.
void OvenControl::tuneAfterStage(ReflowStage stage, int zone) {
    if (_prevZone >= 0 && _prevStage != STAGE_COOLDOWN && _recipe.fineTuneEnabled) {
        PidGains& g = _recipe.heaterGains[_prevZone];
        _tuner.fineTuneZone(_metrics, g);
        ESP_LOGI(TAG, "Zone %d fine-tuned: kp=%.2f ki=%.3f kd=%.2f", _prevZone, g.kp, g.ki, g.kd);
    }
    _tuner.resetMetrics(_metrics);
    _prevStage = stage;
    _prevZone = zone;
}

// One control step of a reflow or bake run
void OvenControl::runStep(const TemperatureData& temps, int64_t nowUs) {
    _profile.update(nowUs, temps.avg);
    if (_profile.waitedTooLong()) {
        stop(STOP_TOO_SLOW);
        return;
    }
    ThermalTelemetry& t = _status.telemetry;
    t.elapsedSec = _profile.elapsedSec();
    t.waiting = _profile.isWaiting();
    t.setpoint = _profile.getSetpoint(t.elapsedSec);
    t.stage = _profile.currentStage(temps.avg);
    t.actualTemp = temps.avg;

    // The integral is kept between stages: it holds the power that the oven needs
    const int zone = _tuner.selectZone(t.stage);
    if (zone != _prevZone)
        tuneAfterStage(t.stage, zone);

    if (t.stage == STAGE_COMPLETE) {
        _pid.reset();
        t.heaterPower = 0.0f;
        t.coolingPower = 0.0f;
        OvenResult& result = _status.result;
        result.calibration = false;
        result.recipeIndex = _recipeIndex;
        result.tuned = _recipe.fineTuneEnabled && _recipeIndex >= 0 && !_profile.wasAborted();
        for (int z = 0; z < PID_ZONES; z++)
            result.heaterGains[z] = _recipe.heaterGains[z];
        result.count++;
        _status.state = OVEN_IDLE;
        return;
    }

    // While waiting, the heater is at its limit, which says nothing about the gains
    if (!t.waiting)
        _tuner.updateMetrics(_metrics, temps.avg, t.setpoint);

    const ReflowRecipe* recipe = _profile.getRecipe();
    _pid.setSetpoint(t.setpoint);
    _pid.setGains(recipe->heaterGains[zone]);
    _pid.setCoolingGains(recipe->coolingGains[zone]);

    // Heater off during cooldown; the fan follows the falling setpoint. An oven that is still warm
    // at the start waits for the ramp instead of being cooled.
    const bool heating = t.stage != STAGE_COOLDOWN;
    const float rampRate = t.waiting ? 0.0f : _profile.getRampRate(t.elapsedSec);
    _pid.setFeedforward(heating ? AITuner::feedforward(_calib, rampRate, t.setpoint) : 0.0f);
    _pid.compute(temps.avg, _pid.getPidIntervalMs() / 1000.0f, heating, t.stage != STAGE_PREHEAT);
    t.heaterPower = _pid.getOutput();
    t.coolingPower = _pid.getCoolingOutput();
}
