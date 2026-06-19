#pragma once
// Stub for freertos/FreeRTOS.h — minimal type definitions for host builds

#include <cstdint>

typedef uint32_t TickType_t;
typedef void* SemaphoreHandle_t;

#define pdMS_TO_TICKS(x) ((TickType_t)(x))
#define portMAX_DELAY 0xFFFFFFFFU
#define pdTRUE  1
#define pdFALSE 0
