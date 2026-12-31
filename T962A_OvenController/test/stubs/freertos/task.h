#pragma once
// Stub for freertos/task.h — minimal task API stubs for host builds

#include "FreeRTOS.h"
#include "esp_timer.h"

// Runs during each delay, in place of the time passing. One tick is 1 ms.
inline void (*g_stubDelayHook)() = nullptr;

static inline TickType_t xTaskGetTickCount() { return (TickType_t)(g_stubTimeUs / 1000); }
static inline void vTaskDelay(TickType_t ticks) {
    if (g_stubDelayHook)
        g_stubDelayHook();
    else
        g_stubTimeUs += (int64_t)ticks * 1000;
}
