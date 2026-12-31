#include "AITuner.h"
#include "Config.h"
#include <cmath>

AITuner::AITuner() : _heatDeadTimeSec(0.0f), _coolDeadTimeSec(0.0f) {}

int AITuner::selectZone(ReflowStage stage) const {
    switch (stage) {
        case STAGE_PREHEAT:
            return 0;
        case STAGE_SOAK:
            return 1;
        case STAGE_REFLOW:
        case STAGE_HOLD:
            return 2;
        case STAGE_COOLDOWN:
            return 3;
        default:
            return 4;
    }
}

PidGains AITuner::scheduleHeaterGains(const PidGains* zoneGains, int zone) const {
    return zoneGains[zone];
}

PidGains AITuner::scheduleCoolingGains(const PidGains* zoneGains, int zone) const {
    return zoneGains[zone];
}

static void clampGains(PidGains& g) {
    g.kp = fmaxf(FINE_TUNE_KP_MIN, fminf(FINE_TUNE_KP_MAX, g.kp));
    g.ki = fmaxf(FINE_TUNE_KI_MIN, fminf(FINE_TUNE_KI_MAX, g.ki));
    g.kd = fmaxf(FINE_TUNE_KD_MIN, fminf(FINE_TUNE_KD_MAX, g.kd));
}

void AITuner::setDefaultGains(ReflowRecipe& recipe) {
    for (int z = 0; z < PID_ZONES; z++) {
        recipe.heaterGains[z] = {DEFAULT_KP, DEFAULT_KI, DEFAULT_KD};
        recipe.coolingGains[z] = {DEFAULT_COOLING_KP, 0.0f, 0.0f};
    }
}

PidGains AITuner::gainsFromStepResponse(float deadTimeSec, float ratePerSec) {
    const float dead = fmaxf(deadTimeSec, 0.1f);
    const float rate = fmaxf(ratePerSec, 0.01f);
    PidGains g;
    g.kp = 100.0f * 0.5f / (rate * dead); // percent of full power
    g.ki = g.kp / (8.0f * dead);
    g.kd = g.kp * 0.5f * dead;
    clampGains(g);
    return g;
}

void AITuner::applyCalibration(ReflowRecipe& recipe, const CalibData& calib) {
    const float heatDead =
        calib.heatDeadTimeMs > 0 ? calib.heatDeadTimeMs / 1000.0f : CALIB_DEFAULT_DEAD_TIME_SECS;
    const float coolDead = calib.coolDeadTimeMs > 0 ? calib.coolDeadTimeMs / 1000.0f : heatDead;
    // In the order of selectZone(): preheat, soak, reflow and hold, cooldown, idle
    const float stageTemp[PID_ZONES] = {recipe.preheatTemp, recipe.soakTemp, recipe.peakTemp,
                                        recipe.peakTemp, recipe.peakTemp};
    setDefaultGains(recipe);
    for (int z = 0; z < PID_ZONES; z++) {
        const float heatRate = rateForTemp(calib.heatRate, stageTemp[z]);
        const float coolRate = rateForTemp(calib.coolRate, stageTemp[z]);
        if (heatRate > 0.0f)
            recipe.heaterGains[z] = gainsFromStepResponse(heatDead, heatRate);
        if (coolRate > 0.0f) // proportional only
            recipe.coolingGains[z] = {gainsFromStepResponse(coolDead, coolRate).kp, 0.0f, 0.0f};
    }
}

float AITuner::feedforward(const CalibData& calib, float rampRate, float temp) {
    const float rate = rateForTemp(calib.heatRate, temp);
    if (rampRate <= 0.0f || rate <= 0.0f)
        return 0.0f;
    return fminf(rampRate / rate, 1.0f) * FF_CAP_PCT;
}

void AITuner::setDeadTime(float heatDeadTimeSec, float coolDeadTimeSec) {
    _heatDeadTimeSec = heatDeadTimeSec;
    _coolDeadTimeSec = coolDeadTimeSec;
}

float AITuner::getHeatDeadTime() const {
    return _heatDeadTimeSec;
}
float AITuner::getCoolDeadTime() const {
    return _coolDeadTimeSec;
}

void AITuner::reset() {}

void AITuner::resetMetrics(ZoneMetrics& m) const {
    m = ZoneMetrics();
}

void AITuner::updateMetrics(ZoneMetrics& m, float temp, float setpoint) const {
    const float error = temp - setpoint;
    m.sampleCount++;
    if (!m.settled) {
        if (fabsf(error) > FINE_TUNE_SETTLE_BAND_C)
            return;
        m.settled = true;
        m.errorMin = m.errorMax = error;
    }
    m.settledCount++;
    m.errorAbsSum += fabsf(error);
    m.errorMin = fminf(m.errorMin, error);
    m.errorMax = fmaxf(m.errorMax, error);
    m.maxOvershoot = fmaxf(m.maxOvershoot, error);

    // Sensor noise around the setpoint is not an oscillation
    const int side = error > FINE_TUNE_CROSSING_C ? 1 : error < -FINE_TUNE_CROSSING_C ? -1 : 0;
    if (side != 0) {
        if (m.side != 0 && side != m.side)
            m.crossings++;
        m.side = side;
    }
}

void AITuner::fineTuneZone(const ZoneMetrics& m, PidGains& g) const {
    if (m.settledCount == 0)
        return; // the oven never got there, which says nothing about the gains

    const float meanError = m.errorAbsSum / m.settledCount;
    const bool oscillates = m.crossings > 2 && m.errorMax - m.errorMin > FINE_TUNE_OSCILLATION_C;

    if (m.maxOvershoot > FINE_TUNE_OVERSHOOT_C) {
        g.kp *= (1.0f - FINE_TUNE_ADJUST_RATE);
        g.kd *= (1.0f + FINE_TUNE_ADJUST_RATE);
    }
    if (oscillates) {
        g.kp *= (1.0f - FINE_TUNE_ADJUST_RATE);
        g.kd *= (1.0f + FINE_TUNE_DAMP_RATE);
    } else if (meanError > FINE_TUNE_STEADY_ERROR_C) {
        g.ki *= (1.0f + FINE_TUNE_ADJUST_RATE);
    }
    clampGains(g);
}
