#pragma once
// Only what the SPI part of the display driver needs to compile. The KS0108 does not use it.
#include <cstddef>
typedef int esp_err_t;
#ifndef ESP_OK
#define ESP_OK 0
#endif
typedef void* spi_device_handle_t;
struct spi_device_interface_config_t {
    int mode;
    int clock_speed_hz;
    int spics_io_num;
    int queue_size;
};
struct spi_transaction_t {
    size_t length;
    const void* tx_buffer;
};
#define SPI2_HOST 1
static inline int spi_bus_add_device(int, const spi_device_interface_config_t*,
                                     spi_device_handle_t*) {
    return 0;
}
static inline int spi_device_transmit(spi_device_handle_t, spi_transaction_t*) { return 0; }
