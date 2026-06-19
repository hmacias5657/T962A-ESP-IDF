# LESSONS.md — Portfolio Anti-Patterns & Lessons Learned

> Audited mistakes and anti-patterns from real projects.
> Referenced by `ORCHESTRATION.agnostic.md` §11.

---

## OvenController (T962A_ReflowOven-ESP-IDF)

### Display Migration (v1.9.0)

| Field | Detail |
|-------|--------|
| **Context** | Migrating display driver from SSD1306 (SPI OLED) to KS0108 (8-bit parallel GLCD) |
| **Anti-pattern** | Assuming SPI pins remain free after switching to parallel protocol; not auditing GPIO allocation before migration |
| **Mistake** | Buzzer (GPIO 18) and I2C SCL (GPIO 23) conflicted with freed SPI pins — discovered only after layout |
| **Resolution** | Full pinout redesign: 12 pins allocated for LCD parallel bus, all 5 buttons moved to input-only pins (GPIO 34,36–39), fan PWM moved to GPIO 0 |
| **Lesson** | When migrating peripherals, audit ALL GPIO allocations upfront. 25 of 26 usable GPIOs consumed; only GPIO 12 free (strapping pin, dangerous) |
| **Prevention** | Maintain a GPIO allocation table in AGENTS.md; verify before any pin-related change |

### NVS Write Wear

| Field | Detail |
|-------|--------|
| **Context** | Persisting measured zero-cross half-cycle period to NVS |
| **Anti-pattern** | Writing NVS on every measurement cycle (every ~2s during operation) |
| **Mistake** | Unbounded NVS writes would wear out flash (typical ESP32 NVS rated for ~100K writes per sector) |
| **Resolution** | Only persist when delta > 50µs from stored value; compare before write |
| **Lesson** | Flash has finite write cycles. Always add hysteresis or thresholds before persisting sensor data |
| **Prevention** | Rule: no NVS write without a delta threshold; document threshold in Config.h |

### Zero-Crossing Measurement Timeout

| Field | Detail |
|-------|--------|
| **Context** | ISR-based line frequency measurement at startup |
| **Anti-pattern** | Blocking indefinitely waiting for ZC interrupts that may never arrive (no mains connected) |
| **Mistake** | `measureLineFrequency()` would hang forever if no AC mains present |
| **Resolution** | 2-second timeout with fallback to default (50Hz / 10000µs half-cycle) |
| **Lesson** | Hardware interrupts may never fire in fault conditions. Always implement timeouts for external signal acquisition |
| **Prevention** | Rule: every ISR-based measurement loop must have a timeout with safe fallback |

### PID Derivative Noise

| Field | Detail |
|-------|--------|
| **Context** | Thermocouple readings contain high-frequency noise from EMI and ADC quantization |
| **Anti-pattern** | Using raw `(error - prevError)/dt` directly in PID equation |
| **Mistake** | Derivative term amplified noise, causing erratic heater output |
| **Resolution** | Single-pole low-pass filter on derivative (alpha=0.3) + EMA on temperature readings (alpha=0.15) |
| **Lesson** | Raw derivative of noisy signals is itself noisy. Always filter before differentiation or filter the derivative |
| **Prevention** | Rule: derivative path must have a low-pass filter; document filter constants in Config.h |

### Feedforward Saturation

| Field | Detail |
|-------|--------|
| **Context** | Adding feedforward control from profile ramp rate |
| **Anti-pattern** | Unbounded feedforward can push total heater output above 100% |
| **Mistake** | Feedforward + PID output could saturate, causing windup and overshoot |
| **Resolution** | Feedforward capped at 80% (`FF_CAP_PCT`); total output clamped to [0, 1] after combination |
| **Lesson** | Feedforward is open-loop; it can be wrong. Always cap it and clamp the combined output |
| **Prevention** | Rule: any additive control term must be bounded before combination; clamp final output |

### U8G2 Pin Macros

| Field | Detail |
|-------|--------|
| **Context** | Integrating U8G2 library as ESP-IDF component |
| **Anti-pattern** | Forgetting to define `U8X8_USE_PINS` before including `u8g2.h` |
| **Mistake** | Pin configuration macros silently undefined; display init fails with no error |
| **Resolution** | Define `U8X8_USE_PINS` in CMakeLists.txt or before include; document in AGENTS.md |
| **Lesson** | Library configuration defines must be set before includes. Silent failures are the hardest to debug |
| **Prevention** | Rule: document all required defines in AGENTS.md conventions; verify in code review |

### I2C Mutex Discipline

| Field | Detail |
|-------|--------|
| **Context** | Shared I2C bus between ADS1015 (temperature) and potential future peripherals |
| **Anti-pattern** | Accessing I2C bus from multiple FreeRTOS tasks without synchronization |
| **Mistake** | Initially no mutex protection; could cause bus corruption if both cores access I2C |
| **Resolution** | All I2C operations protected by `SemaphoreHandle_t` mutex |
| **Lesson** | Shared hardware buses in multi-core systems require synchronization. ESP32 dual-core makes this mandatory |
| **Prevention** | Rule: all bus operations (I2C, SPI) must acquire mutex first; document in AGENTS.md |

### Calibration Sequence Precedence

| Field | Detail |
|-------|--------|
| **Context** | Two sources of PID gains: calibration test (global) and per-profile fine-tuning |
| **Anti-pattern** | Unclear which gain source wins when both exist |
| **Mistake** | Gains could be overwritten unpredictably |
| **Resolution** | Monotonic sequence numbers: `calibSeq` (global) vs `tuneSeq` (per-recipe); whichever action occurred last wins |
| **Lesson** | When multiple systems can modify the same data, use version numbers or timestamps to resolve precedence |
| **Prevention** | Rule: any mutable shared state with multiple writers needs a precedence mechanism |

### Integral Windup Near Peak

| Field | Detail |
|-------|--------|
| **Context** | PID integral accumulates during rapid temperature rise |
| **Anti-pattern** | Integral continues accumulating as setpoint approaches peak, causing overshoot |
| **Mistake** | Large integral at peak causes massive overshoot when temperature crosses setpoint |
| **Resolution** | `resetIntegral()` on every zone transition; Ki suppressed to zero when within 5°C of peak and rate-of-change < 0.5°C/s |
| **Lesson** | Integral management is critical near setpoint transitions. Reset on zone changes; suppress near peaks |
| **Prevention** | Rule: always implement integral reset on significant setpoint changes; document conditions |