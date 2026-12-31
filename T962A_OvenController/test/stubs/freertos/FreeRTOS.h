#pragma once
// Stub for freertos/FreeRTOS.h — minimal type definitions for host builds

#include <cstdint>

typedef uint32_t TickType_t;
typedef void* SemaphoreHandle_t;

#define pdMS_TO_TICKS(x) ((TickType_t)(x))
#define portTICK_PERIOD_MS 1
#define portMAX_DELAY 0xFFFFFFFFU
#define pdTRUE  1
#define pdFALSE 0

// Critical sections are no-ops: host tests are single-threaded
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) ((void)(mux))
#define portEXIT_CRITICAL(mux) ((void)(mux))
#define portENTER_CRITICAL_ISR(mux) ((void)(mux))
#define portEXIT_CRITICAL_ISR(mux) ((void)(mux))
