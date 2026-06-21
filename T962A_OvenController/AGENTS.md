# AGENTS.md — T962A_OvenController (ESP-IDF)

## Part I: Project Overview

Adaptive PID Reflow Oven Controller for T962A oven conversion. ESP-IDF v5.x native SDK port. Hardware: ESP32 WROOM, 128x64 GLCD KS0108 (U8G2, 8-bit parallel), 2x K-type thermocouples via ADS1015 (I2C), zero-cross SSR heater control, Bresenham PID distribution.

- **Language**: C++ (ESP-IDF v5.x)
- **Build**: `idf.py build`
- **Host Tests**: `cd test && cmake -B build && cmake --build build && ctest --output-on-failure`

## Part II: Build, Test & Verify

| Phase | Command |
|-------|---------|
| Build Firmware | `idf.py build` |
| Build Host Tests | `cd T962A_OvenController/test && cmake -B build && cmake --build build` |
| Run Host Tests | `cd T962A_OvenController/test/build && ctest --output-on-failure` |
| Format Check | `clang-format --dry-run -Werror` |
| Static Analysis | `clang-tidy` |

### Verification Ladder
- **Level 1 (Always)**: `idf.py build` succeeds
- **Level 2 (If tooling exists)**: `clang-format --dry-run -Werror`, `clang-tidy`

## Part III: Subagent Role Mapping

| Role | What to do |
|------|------------|
| **explore** | Read source, Config.h, SharedData.h; understand ESP-IDF vs Arduino differences |
| **coder** | Edit .cpp/.h files; ensure `extern "C"` for app_main |
| **builder** | Run `idf.py build` (firmware) and cmake + ctest (host tests) |
| **tester** | Run `cd test/build && ctest --output-on-failure` |
| **verifier** | Check includes, IRAM_ATTR markers, I2C mutex discipline |
| **docs** | Update AGENTS.md, README.md, user_manual.md |

## Part IV: Key Architecture Notes

### ESP-IDF Replacements (vs Arduino)
| Arduino API | ESP-IDF Replacement |
|-------------|-------------------|
| `Arduino.h` | `esp_log.h`, `freertos/FreeRTOS.h`, `driver/gpio.h`, `driver/ledc.h`, `driver/i2c_master.h`, `nvs_flash.h` |
| `pinMode`/`digitalWrite`/`digitalRead` | `gpio_set_direction`/`gpio_set_level`/`gpio_get_level` |
| `attachInterrupt` | `gpio_install_isr_service` + `gpio_isr_handler_add` |
| `millis()` | `esp_timer_get_time() / 1000` |
| `delay(ms)` | `vTaskDelay(pdMS_TO_TICKS(ms))` |
| `Serial.printf` | `ESP_LOGI` |
| `ledcSetup`/`ledcAttachPin` | `ledc_timer_config` + `ledc_channel_config` |
| `Preferences` | `nvs_open`/`nvs_get`/`nvs_set`/`nvs_commit`/`nvs_close` |
| `setup()`+`loop()` | `app_main()` |
| `Adafruit_ADS1X15` | Custom `ADS1015_Driver` using `i2c_master_transmit/receive` |
| U8G2 SPI constructor with pins | `u8g2_Setup_ks0108_128x64_f` + `u8x8_byte_ks0108` callback + `u8x8_SetPin` for all 12 parallel pins |

### Module Map

| Module | Files | Responsibility |
|--------|-------|----------------|
| Config | `Config.h` | Pin mappings, constants, limits, firmware version, fine-tuning thresholds, feedforward cap |
| SharedData | `SharedData.h` | Structs/enums: ReflowRecipe, PidGains, TemperatureData, ThermalTelemetry, SystemSettings, ZoneMetrics |
| BresenhamPID | `BresenhamPID.h/.cpp` | ZC ISR (IRAM_ATTR) with frequency auto-measure (20-sample average), dual Bresenham channels (heater + cooling fan SSR), PID compute with filtered derivative + feedforward injection. Exposes `getHalfCycleUs()`, `getLineFrequency()`, `getPidIntervalMs()`, `measureLineFrequency()`, `setFeedforward()`, `resetIntegral()` |
| TemperatureReader | `TemperatureReader.h/.cpp` | ADS1015 I2C reads, EMA filter (alpha=0.15), calibration offsets, fault detection on raw values. Exposes `resetFilters()` |
| ADS1015_Driver | `ADS1015_Driver.h/.cpp` | Direct I2C register access (replaces Adafruit library) |
| ProfileEngine | `ProfileEngine.h/.cpp` | 5-stage linear interpolation, bake mode setpoint generation, ramp rate query for feedforward (`getRampRate()`) |
| AITuner | `AITuner.h/.cpp` | Stage-based gain scheduling (`selectZone(ReflowStage)`), ZoneMetrics accumulator (`resetMetrics`, `updateMetrics`), per-zone fine-tuning (`fineTuneZone`) with conservative ±5% adjustments based on overshoot, steady error, oscillation, settling time |
| DisplayRenderer | `DisplayRenderer.h/.cpp` | KS0108 via U8G2 (full frame buffer), full menu system: main menu, recipe list/edit (8 fields including fine-tune toggle), running display with progress bars + mini graph, live plot, settings, bake setup, calibration submenu, calibration test screens (running with live temp graph + results), calibration info viewer (3-page: PID gains / cal data / recipe temps), e-stop. Built-in °C/°F unit conversion helpers (`toDisplayUnit`, `toDisplayRate`, `unitSuffix`, `rateSuffix`). Splash shows firmware version + detected line frequency |
| ButtonDebouncer | `ButtonDebouncer.h/.cpp` | 50ms non-blocking debounce, 5 T962A keys + E-STOP |
| Buzzer | `Buzzer.h/.cpp` | 6 buzzer pattern generator |
| Main | `main.cpp` | `app_main()` entry, NVS init, I2C bus init, ZC frequency measurement + NVS persist, splash screen, task creation. Navigation state (s_menuCursor, s_recipeCursor, s_recipeField, s_showPlot, etc.) drives uiTask menu machine |
| u8g2 (component) | `components/u8g2/` | U8G2 v2.36.19 library built as ESP-IDF component. Provides `u8x8_esp32.c` with generic GPIO callback (`u8x8_gpio_and_delay_esp32`) and byte function placeholder. KS0108 uses `u8x8_byte_ks0108` (U8G2 built-in) for the 8-bit parallel protocol. Define `U8X8_USE_PINS` before including `u8g2.h` |

### Safety Features
- Over-temp protection at 280°C
- Sensor fault detection (<5°C)
- Spatial delta detection (>45°C between TC1 and TC2)
- Hardware E-STOP
- Emergency stop disables both SSR outputs

### Conventions
- C++ with `extern "C"` for `app_main()`
- ISR functions marked `IRAM_ATTR`
- No dynamic memory allocation after startup
- All I2C operations protected by mutex
- Logging via `ESP_LOGI(TAG, ...)` with `#define TAG "OvenCtrl"`
- Frequency measurement resets scan state before ISR is enabled; 2s timeout prevents hang if no mains present
- ISR-only measurement uses `esp_timer_get_time()` (IRAM-safe) and minimal integer math; measurement flag set as last action
- Measured half-cycle persisted to NVS only when delta > 50µs to reduce write wear
- U8G2: define `U8X8_USE_PINS` before `#include "u8g2.h"` to enable `u8x8_SetPin`/`u8x8_GetPinValue` macros
- U8G2 callbacks (`u8x8_byte_ks0108`, `u8x8_gpio_and_delay_esp32`) are C functions; declare with `extern "C"` when called from C++
- KS0108 uses parallel 8-bit protocol (6800-style); no SPI bus needed. LCD pins are driven directly via GPIO.

## Part V: Framework References

- **Central Orchestration**: `AGENTS.md` (OpenCode Config hub)
- **Commands Registry**: `PROJECTS.md`
- **Lessons**: `LESSONS.md`
- **Agent Definitions**: `~/.config/opencode/agents/*.md`
