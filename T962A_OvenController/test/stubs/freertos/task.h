#pragma once
// Stub for freertos/task.h — minimal task API stubs for host builds

#include "FreeRTOS.h"

static inline TickType_t xTaskGetTickCount() { return 0; }
static inline void vTaskDelay(TickType_t) {}
