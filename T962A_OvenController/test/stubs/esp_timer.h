#pragma once
// Stub for ESP-IDF esp_timer.h with a clock that tests can set

#include <cstdint>

inline int64_t g_stubTimeUs = 0;

static inline int64_t esp_timer_get_time() { return g_stubTimeUs; }
