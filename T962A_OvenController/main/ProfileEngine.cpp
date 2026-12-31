#include "ProfileEngine.h"
#include <cmath>

static const float AMBIENT_TEMP = 25.0f;
static const uint32_t COOLDOWN_DURATION_SEC = 60;

static float clampSetpoint(float temp) {
    if (!(temp >= MIN_SETPOINT_C)) // also true for NaN
        return MIN_SETPOINT_C;
    return fminf(temp, MAX_SETPOINT_C);
}

void clampRecipeTemps(ReflowRecipe& recipe) {
    recipe.preheatTemp = clampSetpoint(recipe.preheatTemp);
    recipe.soakTemp = clampSetpoint(recipe.soakTemp);
    recipe.peakTemp = clampSetpoint(recipe.peakTemp);
}

ProfileEngine::ProfileEngine()
    : _loaded(false),
      _lastUs(0),
      _elapsedUs(0),
      _waitedUs(0),
      _maxWaitUs(0),
      _waiting(false),
      _waitingForPeak(false),
      _aborted(false) {
    _recipe = ReflowRecipe();
}

void ProfileEngine::loadRecipe(const ReflowRecipe& recipe) {
    _recipe = recipe;
    clampRecipeTemps(_recipe); // every run passes through here
    _loaded = true;
}

void ProfileEngine::start(int64_t nowUs, uint32_t maxWaitSec) {
    _lastUs = nowUs;
    _elapsedUs = 0;
    _waitedUs = 0;
    _maxWaitUs = (int64_t)maxWaitSec * 1000000;
    _waiting = false;
    _waitingForPeak = false;
    _aborted = false;
}

void ProfileEngine::abort() {
    if (!_loaded || _aborted)
        return;
    _aborted = true;
    _waiting = false;
    _waitingForPeak = false;
    const int64_t cooldownStartUs = (int64_t)(getTotalDuration() - COOLDOWN_DURATION_SEC) * 1000000;
    if (_elapsedUs < cooldownStartUs)
        _elapsedUs = cooldownStartUs;
}

bool ProfileEngine::wasAborted() const {
    return _aborted;
}

void ProfileEngine::update(int64_t nowUs, float temp) {
    const int64_t step = nowUs - _lastUs;
    _lastUs = nowUs;
    if (!_loaded)
        return;

    const uint32_t t = elapsedSec();
    const ReflowStage stage = getStage(t);
    const bool heating = stage == STAGE_PREHEAT || stage == STAGE_SOAK || stage == STAGE_REFLOW ||
                         stage == STAGE_HOLD;
    const int64_t reflowEndUs =
        (int64_t)(_recipe.rampTimeSec + _recipe.soakTimeSec + _recipe.reflowTimeSec) * 1000000;
    // A bake has no rise to a peak, so it does not wait at its end
    const bool peakDue = !_aborted && _recipe.peakTemp > _recipe.soakTemp &&
                         _elapsedUs <= reflowEndUs && _elapsedUs + step > reflowEndUs;

    _waitingForPeak = peakDue && temp < _recipe.peakTemp - PEAK_REACHED_C;
    _waiting = _waitingForPeak || (heating && temp < getSetpoint(t) - PROFILE_MAX_LAG_C);
    if (_waiting) {
        _waitedUs += step;
        if (_waitingForPeak)
            _elapsedUs = reflowEndUs; // setpoint stays at the peak
    } else {
        _elapsedUs += step;
    }
}

uint32_t ProfileEngine::elapsedSec() const {
    return (uint32_t)(_elapsedUs / 1000000);
}

bool ProfileEngine::isWaiting() const {
    return _waiting;
}

bool ProfileEngine::waitedTooLong() const {
    return _waitedUs > _maxWaitUs;
}

ReflowStage ProfileEngine::currentStage(float temp) const {
    if (_aborted && temp <= COOLDOWN_END_C)
        return STAGE_COMPLETE;
    return _waitingForPeak ? STAGE_REFLOW : getStage(elapsedSec(), temp);
}

float ProfileEngine::getSetpoint(uint32_t elapsedSec) const {
    if (!_loaded)
        return 0.0f;
    if (_aborted)
        return AMBIENT_TEMP;

    uint32_t t = elapsedSec;

    uint32_t tRampEnd = _recipe.rampTimeSec;
    uint32_t tSoakEnd = tRampEnd + _recipe.soakTimeSec;
    uint32_t tReflowEnd = tSoakEnd + _recipe.reflowTimeSec;
    uint32_t tHoldEnd = tReflowEnd + _recipe.holdTimeSec;
    uint32_t tCoolEnd = tHoldEnd + COOLDOWN_DURATION_SEC;

    if (t <= tRampEnd) {
        return interpolate((float)t, 0, (float)tRampEnd, AMBIENT_TEMP, rampTarget(_recipe));
    } else if (t <= tSoakEnd) {
        return interpolate((float)t, (float)tRampEnd, (float)tSoakEnd, rampTarget(_recipe),
                           _recipe.soakTemp);
    } else if (t <= tReflowEnd) {
        return interpolate((float)t, (float)tSoakEnd, (float)tReflowEnd, _recipe.soakTemp,
                           _recipe.peakTemp);
    } else if (t <= tHoldEnd) {
        return _recipe.peakTemp;
    } else if (t <= tCoolEnd) {
        return interpolate((float)t, (float)tHoldEnd, (float)tCoolEnd, _recipe.peakTemp,
                           AMBIENT_TEMP);
    } else {
        return AMBIENT_TEMP;
    }
}

float ProfileEngine::getRampRate(uint32_t elapsedSec) const {
    if (!_loaded)
        return 0.0f;

    ReflowStage stage = getStage(elapsedSec);

    switch (stage) {
        case STAGE_PREHEAT: {
            if (_recipe.rampTimeSec == 0)
                return 0.0f;
            return (rampTarget(_recipe) - AMBIENT_TEMP) / _recipe.rampTimeSec;
        }
        case STAGE_SOAK:
            return (_recipe.soakTemp - rampTarget(_recipe)) / _recipe.soakTimeSec;
        case STAGE_REFLOW: {
            if (_recipe.reflowTimeSec == 0)
                return 0.0f;
            return (_recipe.peakTemp - _recipe.soakTemp) / _recipe.reflowTimeSec;
        }
        case STAGE_COOLDOWN:
            return -1.0f;
        default:
            return 0.0f;
    }
}

ReflowStage ProfileEngine::getStage(uint32_t elapsedSec) const {
    if (!_loaded)
        return STAGE_IDLE;

    uint32_t t = elapsedSec;
    if (t < _recipe.rampTimeSec)
        return STAGE_PREHEAT;
    t -= _recipe.rampTimeSec;
    if (t < _recipe.soakTimeSec)
        return STAGE_SOAK;
    t -= _recipe.soakTimeSec;
    if (t < _recipe.reflowTimeSec)
        return STAGE_REFLOW;
    t -= _recipe.reflowTimeSec;
    if (t < _recipe.holdTimeSec)
        return STAGE_HOLD;
    t -= _recipe.holdTimeSec;
    if (t < COOLDOWN_DURATION_SEC)
        return STAGE_COOLDOWN;
    return STAGE_COMPLETE;
}

ReflowStage ProfileEngine::getStage(uint32_t elapsedSec, float temp) const {
    ReflowStage stage = getStage(elapsedSec);
    if (stage == STAGE_COMPLETE && temp > COOLDOWN_END_C &&
        elapsedSec < getTotalDuration() + COOLDOWN_EXTRA_MAX_SEC)
        return STAGE_COOLDOWN;
    return stage;
}

// Preheat never exceeds soak, and without a soak stage the ramp goes straight to soak temperature
float ProfileEngine::rampTarget(const ReflowRecipe& recipe) {
    return recipe.soakTimeSec == 0 ? recipe.soakTemp : fminf(recipe.preheatTemp, recipe.soakTemp);
}

uint32_t ProfileEngine::getTotalDuration() const {
    if (!_loaded)
        return 0;
    return _recipe.rampTimeSec + _recipe.soakTimeSec + _recipe.reflowTimeSec + _recipe.holdTimeSec +
           COOLDOWN_DURATION_SEC;
}

const ReflowRecipe* ProfileEngine::getRecipe() const {
    return _loaded ? &_recipe : nullptr;
}

float ProfileEngine::interpolate(float t, float t0, float t1, float v0, float v1) const {
    if (t1 <= t0)
        return v1; // no ramp, as in bake mode: go straight to the target
    float ratio = (t - t0) / (t1 - t0);
    ratio = fmaxf(0.0f, fminf(1.0f, ratio));
    return v0 + ratio * (v1 - v0);
}
