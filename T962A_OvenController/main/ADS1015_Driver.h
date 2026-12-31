#pragma once

#include <stdint.h>
#include "driver/i2c_master.h"

class ADS1015_Driver {
public:
    bool init(i2c_master_bus_handle_t bus, uint8_t addr = 0x48);
    // Runs one conversion on AIN0-AIN3 against GND. Returns false, leaving raw unchanged, if the
    // converter does not respond or does not finish.
    bool readChannel(uint8_t channel, int16_t& raw);

private:
    i2c_master_dev_handle_t _dev = nullptr;
    bool readRegister(uint8_t reg, uint16_t& value);
    bool writeRegister(uint8_t reg, uint16_t value);
};
