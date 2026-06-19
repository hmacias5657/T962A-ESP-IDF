#pragma once
// Host-side stubs for ESP-IDF types and functions
// Allows compiling pure-math code without the ESP-IDF toolchain

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>

// IRAM_ATTR is empty on host (no IRAM concept)
#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif

// GPIO types and constants
typedef int gpio_num_t;
#define GPIO_NUM_0   ((gpio_num_t)0)
#define GPIO_NUM_1   ((gpio_num_t)1)
#define GPIO_NUM_2   ((gpio_num_t)2)
#define GPIO_NUM_4   ((gpio_num_t)4)
#define GPIO_NUM_5   ((gpio_num_t)5)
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

// GPIO stub functions
static inline int gpio_set_level(gpio_num_t, uint32_t) { return 0; }
static inline int gpio_get_level(gpio_num_t) { return 0; }

// LEDC stubs (needed by Config.h)
typedef int ledc_channel_t;
typedef int ledc_timer_t;
#define LEDC_CHANNEL_0 ((ledc_channel_t)0)
#define LEDC_TIMER_8_BIT ((ledc_timer_t)0)
#define SYS_FAN_PWM_FREQ 25000

// esp_timer stub
static inline int64_t esp_timer_get_time() { return 0; }

// FreeRTOS stubs
typedef uint32_t TickType_t;
static inline TickType_t xTaskGetTickCount() { return 0; }
#define pdMS_TO_TICKS(x) ((TickType_t)(x))
static inline void vTaskDelay(TickType_t) {}

// Semaphore stub
typedef void* SemaphoreHandle_t;

// ESP-IDF log stubs (not used in test, but needed for compilation)
#define ESP_LOGI(tag, fmt, ...)
#define ESP_LOGW(tag, fmt, ...)
#define ESP_LOGE(tag, fmt, ...)
