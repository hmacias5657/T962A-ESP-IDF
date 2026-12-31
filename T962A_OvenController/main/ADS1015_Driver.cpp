#include "ADS1015_Driver.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char* TAG = "ADS1015";

static const uint8_t REG_CONVERSION = 0x00;
static const uint8_t REG_CONFIG = 0x01;

// Config register fields
static const uint16_t CFG_START = 0x8000;        // write: start; read: 1 = conversion finished
static const uint16_t CFG_MUX_AIN0_GND = 0x4000; // AIN1-AIN3 follow in steps of CFG_MUX_STEP
static const uint16_t CFG_MUX_STEP = 0x1000;
static const uint16_t CFG_PGA_4V096 = 0x0200;
static const uint16_t CFG_SINGLE_SHOT = 0x0100;
static const uint16_t CFG_920_SPS = 0x0060;
static const uint16_t CFG_COMPARATOR_OFF = 0x0003;

static const int I2C_TIMEOUT_MS = 10;
static const int MAX_READY_POLLS = 5;

bool ADS1015_Driver::init(i2c_master_bus_handle_t bus, uint8_t addr) {
    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = addr;
    dev_cfg.scl_speed_hz = 400000;
    if (bus == nullptr || i2c_master_bus_add_device(bus, &dev_cfg, &_dev) != ESP_OK) {
        _dev = nullptr;
        ESP_LOGE(TAG, "Initialisation failed");
        return false;
    }
    return true;
}

bool ADS1015_Driver::readChannel(uint8_t channel, int16_t& raw) {
    if (_dev == nullptr || channel > 3)
        return false;

    uint16_t config = CFG_START | (CFG_MUX_AIN0_GND + channel * CFG_MUX_STEP) | CFG_PGA_4V096 |
                      CFG_SINGLE_SHOT | CFG_920_SPS | CFG_COMPARATOR_OFF;
    if (!writeRegister(REG_CONFIG, config))
        return false;

    // A conversion takes about 1.1 ms. Until it finishes, the conversion register still holds
    // the previous result, which belongs to the other channel.
    for (int i = 0; i < MAX_READY_POLLS; i++) {
        vTaskDelay(1); // one tick: pdMS_TO_TICKS(2) would be zero at 100 Hz
        uint16_t status = 0;
        if (!readRegister(REG_CONFIG, status))
            return false;
        if (status & CFG_START) {
            uint16_t value = 0;
            if (!readRegister(REG_CONVERSION, value))
                return false;
            raw = (int16_t)value >> 4;
            return true;
        }
    }
    return false;
}

bool ADS1015_Driver::readRegister(uint8_t reg, uint16_t& value) {
    uint8_t data[2] = {};
    if (i2c_master_transmit_receive(_dev, &reg, 1, data, 2, I2C_TIMEOUT_MS) != ESP_OK)
        return false;
    value = (uint16_t)((data[0] << 8) | data[1]);
    return true;
}

bool ADS1015_Driver::writeRegister(uint8_t reg, uint16_t value) {
    uint8_t data[3] = {reg, (uint8_t)(value >> 8), (uint8_t)(value & 0xFF)};
    return i2c_master_transmit(_dev, data, 3, I2C_TIMEOUT_MS) == ESP_OK;
}
