#pragma once

#include "SharedData.h"
#include <stdint.h>

// Measured behaviour of the oven. Rates are stored per temperature band (see tempBand), because an
// oven heats more slowly when it is hot. Profile stages look up the band of their temperature.
struct CalibData {
    float heatRate[PID_ZONES]; // °C/s at full power
    float coolRate[PID_ZONES]; // °C/s at full fan speed, positive
    uint32_t heatDeadTimeMs;   // 0 if not measured
    uint32_t coolDeadTimeMs;
};

int tempBand(float temp);
// Rate for a temperature, or for the nearest band that was measured. 0 if there is none.
float rateForTemp(const float* rates, float temp);

// Heats at full power, then cools at full fan speed, and measures rates and dead times. The caller
// switches the outputs and decides whether to keep the result.
class CalibrationTest {
public:
    void start(float peakTemp, uint32_t nowMs);
    void step(float temp, uint32_t nowMs);

    bool isCooling() const {
        return _phase == COOLING;
    }
    bool isDone() const {
        return _phase == DONE;
    }
    int band() const {
        return _band;
    }
    float currentRate() const {
        return _rate;
    }
    uint32_t elapsedSec() const {
        return (_lastMs - _startMs) / 1000;
    }
    const CalibData& data() const {
        return _data;
    }

private:
    enum Phase : uint8_t { HEATING, COOLING, DONE };
    volatile Phase _phase = DONE;
    CalibData _data = {};
    float _maxTemp = 0.0f;
    float _lastTemp = 0.0f;
    float _rate = 0.0f;
    int _band = 0;
    bool _hasLast = false;
    uint32_t _startMs = 0;
    uint32_t _phaseStartMs = 0;
    uint32_t _lastMs = 0;
};
