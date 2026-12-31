#include "TemperatureReader.h"
#include "Config.h"
#include "esp_log.h"
#include <cmath>

static const char* TAG = "TempReader";

static const float EMA_ALPHA = 0.15f;
static const int READ_ATTEMPTS = 3;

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
    TemperatureData data;
    int16_t raw1 = 0;
    int16_t raw2 = 0;
    if (!readWithRetry(0, raw1) || !readWithRetry(1, raw2)) {
        // No valid measurement: report a fault with the last known temperatures.
        ESP_LOGE(TAG, "Temperature converter not responding");
        data.tc1 = _tc1Filtered + _tc1Offset;
        data.tc2 = _tc2Filtered + _tc2Offset;
        data.avg = (data.tc1 + data.tc2) * 0.5f;
        data.delta = fabsf(data.tc1 - data.tc2);
        data.fault = true;
        return data;
    }

    float rawC1 = rawToCelsius(raw1);
    float rawC2 = rawToCelsius(raw2);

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
    data.fault =
        (rawC1 < SENSOR_FAULT_C) || (rawC2 < SENSOR_FAULT_C) || (data.delta > SPATIAL_DELTA_C);

    return data;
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
    return voltage / TC_AMP_SENSITIVITY;
}
