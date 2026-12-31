#pragma once

#include "SharedData.h"
#include "OvenLink.h"
#include "ADS1015_Driver.h"
#include "driver/i2c_master.h"

class TemperatureReader : public TemperatureSource {
public:
    TemperatureReader();
    void init(i2c_master_bus_handle_t bus);
    TemperatureData readSensors() override;
    void setCalibrationOffset(int sensor, float offset) override;
    float getCalibrationOffset(int sensor) const;
    void resetFilters() override;

private:
    ADS1015_Driver _ads;
    float _tc1Offset;
    float _tc2Offset;
    float _tc1Filtered;
    float _tc2Filtered;
    bool _filterInitialized;
    bool readCelsius(int sensor, float& celsius);
    bool readWithRetry(uint8_t channel, int16_t& raw);
    float rawToCelsius(int16_t raw);
};
