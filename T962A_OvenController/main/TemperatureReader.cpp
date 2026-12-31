#include "TemperatureReader.h"
#include "Config.h"
#include "esp_log.h"
#include <cmath>

static const char* TAG = "TempReader";

// At about 0.2 s per sample this gives a time constant of roughly 1.5 s
static const float EMA_ALPHA = 0.15f;
static const int READ_ATTEMPTS = 3;

// The amplifier runs from 3.3 V and needs some headroom, or the over-temperature limit could
// never be reached.
static_assert(TC_AMP_OFFSET_V + TC_AMP_SENSITIVITY * OVERTEMP_C < 3.0f,
              "Over-temperature limit is outside the amplifier output range");

TemperatureReader::TemperatureReader()
    : _tc1Offset(0.0f),
      _tc2Offset(0.0f),
      _tc1Filtered(0.0f),
      _tc2Filtered(0.0f),
      _filterInitialized(false) {}

void TemperatureReader::init(i2c_master_bus_handle_t bus) {
    _ads.init(bus, ADS1015_ADDR);
}

TemperatureData TemperatureReader::readSensors() {
    TemperatureData data = {};
    float rawC1 = 0.0f;
    float rawC2 = 0.0f;
    if (!readCelsius(0, rawC1) || !readCelsius(1, rawC2)) {
        // No valid measurement: report a fault with the last known temperatures.
        ESP_LOGE(TAG, "Temperature converter not responding");
        data.tc1 = _tc1Filtered + _tc1Offset;
        data.tc2 = _tc2Filtered + _tc2Offset;
        data.avg = (data.tc1 + data.tc2) * 0.5f;
        data.delta = fabsf(data.tc1 - data.tc2);
        data.maxTemp = fmaxf(data.tc1, data.tc2);
        data.fault = true;
        return data;
    }

    if (!_filterInitialized) {
        _tc1Filtered = rawC1;
        _tc2Filtered = rawC2;
        _filterInitialized = true;
    } else {
        _tc1Filtered = EMA_ALPHA * rawC1 + (1.0f - EMA_ALPHA) * _tc1Filtered;
        _tc2Filtered = EMA_ALPHA * rawC2 + (1.0f - EMA_ALPHA) * _tc2Filtered;
    }

    data.tc1 = _tc1Filtered + _tc1Offset;
    data.tc2 = _tc2Filtered + _tc2Offset;
    data.avg = (data.tc1 + data.tc2) * 0.5f;
    data.delta = fabsf(data.tc1 - data.tc2);
    data.maxTemp = fmaxf(rawC1 + _tc1Offset, rawC2 + _tc2Offset);
    data.overTemp = data.maxTemp > OVERTEMP_C;
    data.fault =
        (rawC1 < SENSOR_FAULT_C) || (rawC2 < SENSOR_FAULT_C) || (data.delta > SPATIAL_DELTA_C);

    return data;
}

bool TemperatureReader::readCelsius(int sensor, float& celsius) {
    float offset = (sensor == 0) ? _tc1Offset : _tc2Offset;
    int16_t raw = 0;
    if (!readWithRetry((uint8_t)sensor, raw))
        return false;
    celsius = rawToCelsius(raw);

    // Confirm a reading that would stop the oven, so that a single noise spike does not.
    if (celsius < SENSOR_FAULT_C || celsius + offset > OVERTEMP_C) {
        if (!readWithRetry((uint8_t)sensor, raw))
            return false;
        celsius = rawToCelsius(raw);
    }
    return true;
}

bool TemperatureReader::readWithRetry(uint8_t channel, int16_t& raw) {
    for (int i = 0; i < READ_ATTEMPTS; i++) {
        if (_ads.readChannel(channel, raw))
            return true;
    }
    return false;
}

void TemperatureReader::setCalibrationOffset(int sensor, float offset) {
    if (sensor == 0)
        _tc1Offset = offset;
    else
        _tc2Offset = offset;
}

float TemperatureReader::getCalibrationOffset(int sensor) const {
    return (sensor == 0) ? _tc1Offset : _tc2Offset;
}

void TemperatureReader::resetFilters() {
    _filterInitialized = false;
}

float TemperatureReader::rawToCelsius(int16_t raw) {
    float voltage = (raw * ADS1015_FSR_VOLTS) / 2048.0f;
    return (voltage - TC_AMP_OFFSET_V) / TC_AMP_SENSITIVITY;
}
