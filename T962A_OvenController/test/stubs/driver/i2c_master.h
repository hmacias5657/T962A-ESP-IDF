#pragma once
// Stub for ESP-IDF driver/i2c_master.h. Tests define the bus functions.

#include <cstddef>
#include <cstdint>

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1

typedef void* i2c_master_bus_handle_t;
typedef void* i2c_master_dev_handle_t;
#define I2C_ADDR_BIT_LEN_7 0

struct i2c_device_config_t {
    int dev_addr_length;
    uint16_t device_address;
    uint32_t scl_speed_hz;
};

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t* cfg,
                                    i2c_master_dev_handle_t* dev);
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev, const uint8_t* data, size_t len,
                              int timeout_ms);
esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t dev, const uint8_t* tx, size_t txLen,
                                      uint8_t* rx, size_t rxLen, int timeout_ms);
