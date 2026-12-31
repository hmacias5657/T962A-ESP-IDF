#include "CalibrationTest.h"
#include <cmath>

int tempBand(float temp) {
    if (temp < CALIB_ZONE_0_MAX)
        return 0;
    if (temp < CALIB_ZONE_1_MAX)
        return 1;
    if (temp < CALIB_ZONE_2_MAX)
        return 2;
    if (temp < CALIB_ZONE_3_MAX)
        return 3;
    return 4;
}

float rateForTemp(const float* rates, float temp) {
    const int band = tempBand(temp);
    for (int distance = 0; distance < PID_ZONES; distance++) {
        // Prefer the cooler band
        if (band - distance >= 0 && rates[band - distance] > 0.01f)
            return rates[band - distance];
        if (band + distance < PID_ZONES && rates[band + distance] > 0.01f)
            return rates[band + distance];
    }
    return 0.0f;
}

void CalibrationTest::start(float peakTemp, uint32_t nowMs) {
    _data = {};
    _maxTemp = fminf(peakTemp + 10.0f, MAX_SETPOINT_C);
    _rate = 0.0f;
    _band = 0;
    _hasLast = false;
    _startMs = _phaseStartMs = _lastMs = nowMs;
    _phase = HEATING;
}

void CalibrationTest::step(float temp, uint32_t nowMs) {
    if (_phase == DONE)
        return;

    _band = tempBand(temp);
    if (_hasLast && nowMs != _lastMs) {
        _rate = (temp - _lastTemp) * 1000.0f / (float)(nowMs - _lastMs);
    }
    _hasLast = true;
    _lastTemp = temp;
    _lastMs = nowMs;
    const uint32_t phaseMs = nowMs - _phaseStartMs;

    if (_phase == HEATING) {
        _data.heatRate[_band] = fmaxf(_data.heatRate[_band], _rate);
        if (_data.heatDeadTimeMs == 0 && _rate > CALIB_DT_THRESHOLD)
            _data.heatDeadTimeMs = phaseMs;
        if (temp >= _maxTemp || _band == PID_ZONES - 1 ||
            phaseMs >= CALIB_TEST_TIMEOUT_SECS * 1000U) {
            _phaseStartMs = nowMs;
            _phase = COOLING;
        }
        return;
    }

    _data.coolRate[_band] = fmaxf(_data.coolRate[_band], -_rate);
    if (_data.coolDeadTimeMs == 0 && _rate < -CALIB_DT_THRESHOLD)
        _data.coolDeadTimeMs = phaseMs;
    if (temp <= CALIB_COOLDOWN_TEMP || phaseMs >= CALIB_COOL_TIMEOUT_SECS * 1000U)
        _phase = DONE;
}
