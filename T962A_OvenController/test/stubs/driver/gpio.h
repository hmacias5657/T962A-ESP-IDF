#pragma once
// Stub for ESP-IDF driver/gpio.h

#include <cstdint>
#include <cstddef>

// GPIO pin number type
typedef int gpio_num_t;

// GPIO pin constants used by Config.h and BresenhamPID
#define GPIO_NUM_0   ((gpio_num_t)0)
#define GPIO_NUM_1   ((gpio_num_t)1)
#define GPIO_NUM_2   ((gpio_num_t)2)
#define GPIO_NUM_4   ((gpio_num_t)4)
#define GPIO_NUM_5   ((gpio_num_t)5)
#define GPIO_NUM_12  ((gpio_num_t)12)
#define GPIO_NUM_13  ((gpio_num_t)13)
#define GPIO_NUM_14  ((gpio_num_t)14)
#define GPIO_NUM_15  ((gpio_num_t)15)
#define GPIO_NUM_16  ((gpio_num_t)16)
#define GPIO_NUM_17  ((gpio_num_t)17)
#define GPIO_NUM_18  ((gpio_num_t)18)
#define GPIO_NUM_19  ((gpio_num_t)19)
#define GPIO_NUM_21  ((gpio_num_t)21)
#define GPIO_NUM_22  ((gpio_num_t)22)
#define GPIO_NUM_23  ((gpio_num_t)23)
#define GPIO_NUM_25  ((gpio_num_t)25)
#define GPIO_NUM_26  ((gpio_num_t)26)
#define GPIO_NUM_27  ((gpio_num_t)27)
#define GPIO_NUM_32  ((gpio_num_t)32)
#define GPIO_NUM_33  ((gpio_num_t)33)
#define GPIO_NUM_34  ((gpio_num_t)34)
#define GPIO_NUM_35  ((gpio_num_t)35)
#define GPIO_NUM_36  ((gpio_num_t)36)
#define GPIO_NUM_37  ((gpio_num_t)37)
#define GPIO_NUM_38  ((gpio_num_t)38)
#define GPIO_NUM_39  ((gpio_num_t)39)

// GPIO mode constants
#define GPIO_MODE_DISABLE     0
#define GPIO_MODE_INPUT       1
#define GPIO_MODE_OUTPUT      2
#define GPIO_MODE_OUTPUT_OD   3
#define GPIO_MODE_INPUT_OUTPUT_OD 4
#define GPIO_MODE_INPUT_OUTPUT 5

// GPIO pull constants
#define GPIO_PULLUP_DISABLE   0
#define GPIO_PULLUP_ENABLE    1
#define GPIO_PULLDOWN_DISABLE 0
#define GPIO_PULLDOWN_ENABLE  1

// GPIO interrupt type constants
#define GPIO_INTR_DISABLE     0
#define GPIO_INTR_POSEDGE     1
#define GPIO_INTR_NEGEDGE     2
#define GPIO_INTR_ANYEDGE     3
#define GPIO_INTR_LOW_LEVEL   4
#define GPIO_INTR_HIGH_LEVEL  5

// GPIO config struct (matches ESP-IDF layout for designated initializer compatibility)
struct gpio_config_t {
    uint64_t pin_bit_mask;
    int mode;
    int pull_up_en;
    int pull_down_en;
    int intr_type;
};

// GPIO ISR handler type
typedef void (*gpio_isr_handler_t)(void* arg);

// Stub functions
// Pins configured as outputs. As in ESP-IDF, a mask with a pin that does not exist is rejected.
inline uint64_t g_stubGpioOutputs = 0;
static inline int gpio_config(const gpio_config_t* config) {
    if (config->pin_bit_mask == 0 || config->pin_bit_mask >> 40)
        return 0x102; // ESP_ERR_INVALID_ARG
    if (config->mode == GPIO_MODE_OUTPUT)
        g_stubGpioOutputs |= config->pin_bit_mask;
    return 0;
}
// Called before each change of an output, so tests can simulate a connected device
inline void (*g_stubGpioHook)(gpio_num_t pin, uint32_t level) = nullptr;
// Last level written to each pin, so tests can check the outputs
inline uint32_t g_stubGpioLevel[40] = {};
static inline int gpio_set_level(gpio_num_t pin, uint32_t level) {
    if (pin < 0 || pin >= 40)
        return 0x102; // ESP_ERR_INVALID_ARG
    if (g_stubGpioHook)
        g_stubGpioHook(pin, level);
    g_stubGpioLevel[pin] = level;
    return 0;
}
static inline int gpio_get_level(gpio_num_t pin) { return (int)g_stubGpioLevel[pin]; }
static inline int gpio_install_isr_service(int) { return 0; }
// Interrupt handlers, so that tests can change an input and call its handler
inline gpio_isr_handler_t g_stubGpioIsr[40] = {};
static inline int gpio_isr_handler_add(gpio_num_t pin, gpio_isr_handler_t handler, void*) {
    g_stubGpioIsr[pin] = handler;
    return 0;
}
static inline int gpio_isr_handler_remove(gpio_num_t) { return 0; }
static inline int gpio_set_direction(gpio_num_t, int) { return 0; }
#define GPIO_PULLUP_ONLY 0
static inline int gpio_set_pull_mode(gpio_num_t, int) { return 0; }
