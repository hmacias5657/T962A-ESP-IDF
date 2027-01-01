# Changelog — OvenController

All notable changes to this project will be documented in this file.

## [Unreleased]

### Added
- **Safety:** the oven stops and shows "HEATER STUCK ON" if the temperature keeps rising while the heater is off. This is checked in every state, also after an E-STOP.
- **Safety:** a run stops if the heater is at full power for a minute and either sensor does not follow, which indicates a detached sensor or a dead heater.
- **Safety:** a run stops within about a second if the zero-crossing signal is lost, and cannot start without it. An output could previously stay on.
- **Safety:** a watchdog restarts the controller if a task hangs for 5 seconds. After a crash or watchdog restart, the outputs stay off until the user acknowledges it.
- The stop screen shows the reason for the stop.
- A checklist for the first power-up, `commissioning_checklist.md`, and ratings for the mains parts of the 120 V model and the connections of the original oven in the user manual.
- The profile clock waits for the oven: it pauses while the oven is more than 20 °C behind, and until the peak is reached within 3 °C. The display shows WAIT. A reflow run stops after waiting 5 minutes in total, a bake after 20. Previously a slow oven could finish a profile without melting the solder. Bake time now counts from when the oven is hot.
- A run can be ended normally by pressing S twice. The heater switches off and the oven cools down.
- The stop screen shows both sensor temperatures.
- Recipes can be renamed and deleted: choose a recipe under Edit Recipe.
- Thermocouple offsets can be set under Calibration, while watching the current reading.
- UP and DOWN repeat while held.
- KiCad schematic of a through-hole prototype in `Hardware/Reflow_Oven_Prototype`, with PDF and parts list. USB and the 12 V supply can be connected together, and the display also works from USB. The zero-crossing detector in the manual now uses an H11L1 with a bridge rectifier instead of an H11AA1.
- MIT licence for the project, and the licence text of the U8g2 display library.
- The display reports when settings or recipes cannot be saved or loaded, and when the recipe list is full.

### Changed
- **Recipes:** "Preheat Temp" is now used. The ramp goes to preheat temperature, and the soak stage rises from there to soak temperature. It was ignored before, so existing recipes run differently.
- PID gains are now in percent of full power, with new defaults (4 / 0.03 / 40, cooling 5) chosen on simulated ovens. Run the calibration again if you calibrated with an earlier version.
- Recipes are stored in a new format with a version number and a checksum. Existing recipes are converted at the first start. They get a soak time of 60 seconds, which was never saved before, and new gains. Check them before use. Earlier firmware cannot read the new format.
- Settings screen: F4 moves to the next setting, and F1/F2 change it.
- The calibration test computes gains with the SIMC rules instead of Ziegler-Nichols, which overshot in simulation.
- Heater and fan pulses are spread evenly in full mains cycles, instead of one block every 2 to 2.5 seconds.
- **Wiring:** pins now suit ESP32-WROOM-32 boards, which have no GPIO 37 or 38. F2 moves to GPIO 5, F3 to GPIO 0 and LCD D7 to GPIO 12. See "Wiring" in the user manual.
- **Wiring, safety:** the E-STOP button must now have a **normally closed** contact between GPIO 35 and GND. A broken wire stops the oven. With a normally open button the oven stays stopped. The button stops both outputs through its own interrupt instead of waiting for the display task, also works if it is held at power-up, and must be released before a stop can be acknowledged.
- **Wiring:** the system fan is no longer controlled and must be wired to run continuously. Its PWM output was never switched on.
- **Safety:** temperatures are scaled for AD8495 amplifiers (5 mV/°C, 1.25 V offset). The previous 10 mV/°C would have shown about half the real value.
- Project settings are now committed in `sdkconfig.defaults`: 4 MB flash, custom partition table, 240 MHz CPU, watchdog. An existing local `sdkconfig` must be regenerated with `idf.py set-target esp32` to pick them up.
- The custom partition table is now actually used. The `nvs2` partition was reduced to 128 KB so that the table fits in 4 MB of flash. Settings saved by earlier builds may be lost, because those used the default table.
- The control and display tasks exchange messages instead of sharing variables. `main.cpp` is split into run control, user interface and storage.
- "No recipes yet" is shown when a list of recipes is empty.
- CI also checks the code for likely faults with `clang-tidy`, and the host tests cover more of the safety checks, calibration and run control.
- There is one README, in the project root. README and user manual now describe the current firmware.
- ESP-IDF is pinned to 5.2.x (5.2.2 in CI).
- Source files reformatted with `clang-format` 18.1.8; no functional change.

### Fixed
- **Display:** the display library and the firmware used different layouts of the same data, so setting the LCD pins overwrote the library's memory. The LCD pins were also not set as outputs. Either fault could stop the display from working. Tested with a simulated display only.
- All text fits on the screen. Parts of the calibration screens were cut off, including the key to save the results.
- A new recipe can no longer replace another one with the same automatic name.
- Soak time is saved. It was 0 after every restart.
- Stored recipes, settings and calibration values are checked when loaded. Damaged recipes are left out.
- The buzzer switches off at the end of each pattern and when a stop is acknowledged. The E-STOP alarm now sounds until then.
- Max Bake can be selected in the settings, and the bake screen no longer starts above it.
- The temperature graph keeps moving. It stopped after 480 samples, about 16 to 19 minutes.
- Fine-tuning results are saved to the recipe, once, after a completed run. They were lost before.
- Fine-tuning compares the temperature with the current setpoint. It previously treated every ramp as an overshoot. It is now off by default; recipes saved earlier keep their setting.
- Calibration results are looked up by temperature. Measured temperature bands were previously used as if they were profile stages.
- Measured cooling rates and the cooling dead time are now used.
- The calibration cooling limit of 5 minutes counts from the start of cooling, not from power-up. Cancelling a calibration keeps the previous results.
- The heater worked almost as an on/off switch: an error of 0.5 °C gave full power. Power is now proportional, the integral no longer builds up during a long heat-up, and it is kept between stages. On four simulated ovens, a 150 °C bake stays within 1 °C, compared with 5 to 12 °C before.
- Saved PID gains no longer shrink slightly with each save.
- Every run now starts from the beginning. Only the first run after power-up did so before.
- The cooling fan runs when the oven is too hot. It previously ran when the oven was too cold. Heater and fan are never on together, and cooling starts 5 °C above the setpoint.
- The fan runs during cooldown, which now continues until the oven is below 100 °C, for at most 5 minutes after the profile ends.
- The peak hold keeps heating. It was treated as cooldown, which switched the heater off. The display shows a separate HOLD stage.
- Profile times use the real clock. Stages previously took about 1% (60 Hz) to 22% (50 Hz) longer than set.
- Mains frequency is measured correctly (it read about 5% too high), and implausible values are rejected.
- Bake mode starts at its target temperature instead of 25 °C.
- The display is initialised before the UI task uses it. The previous order could crash at startup.
- **Safety:** acknowledging a stop can no longer clear a second stop that happens at the same moment.
- **Safety:** both outputs are switched off as the first step at startup.
- **Safety:** the heater and fan switched back on after an E-STOP or fault, and could stay on after it was acknowledged. A stop now blocks both outputs until it is acknowledged, and they stay off afterwards. Tested on a computer only, not on hardware.
- **Safety:** outputs are forced off whenever no run or calibration test is active, including after a calibration test is stopped.
- **Safety:** thermocouple 2 was never read; both readings came from thermocouple 1. Both are now read, so the sensor difference check works. An oven with TC2 missing or wired wrongly will now report a fault.
- **Safety:** temperature readings could be stale or random. The firmware now waits for each conversion to finish and retries failed reads. If the converter does not respond, it reports a fault.
- **Safety:** the over-temperature check used the slow, averaged temperature and only ran during a run or calibration test. Each sensor is now checked without filtering, about five times a second, in every state.
- **Safety:** runs and calibration tests cannot start while a sensor is faulty or the oven is too hot. An over-temperature stop can only be acknowledged once both sensors read below 280 °C.
- **Safety:** setpoints are limited to 270 °C, and the over-temperature stop is now at 290 °C. Both limits were 280 °C, so high peaks could stop the oven. Stored recipes with higher values are reduced at startup, and the calibration test no longer heats above 270 °C.
- The temperature used for control and display lags by about 1.5 s instead of 13 s.
- Key presses without a function during a run are discarded. An S press could previously acknowledge a later E-STOP or start another run.
- Clean builds failed because the firmware renaming step ran before the binary existed. Incremental builds labelled the previous firmware as the new one.
- CI: load the ESP-IDF environment, repair the invalid `.clang-format`, and pin the `clang-format` version.

### Removed
- Code that was never used: gain scheduling functions, unused settings and buzzer patterns, and integral and derivative gains for the fan, which had no effect.

## [1.11.0] — 2026-06-03

### Added
- **Feedforward control**: Heater output now combines PID + feedforward from profile ramp rate. Feedforward = `(dTarget/dt) / heatingRate[zone] * maxOutput`, capped at 80%. Allows the PID to correct only residual error rather than overcoming the full thermal load — the biggest improvement beyond the original Gemini design.
- **EMA temperature filtering**: Single-pole exponential moving average (`alpha=0.15`) applied to both thermocouple readings after raw-to-Celsius conversion. Fault detection still uses raw values. `resetFilters()` called at each run start to prevent stale state bleeding between cycles.
- **Derivative low-pass filter**: Raw derivative `(error - prevError)/dt` is smoothed through a 0.3/0.7 single-pole filter before entering the PID equation. Prevents noise amplification from thermocouple jitter.
- **Stage-based gain scheduling**: `AITuner::selectZone()` now accepts `ReflowStage` (PREHEAT/SOAK/REFLOW/COOLDOWN) instead of temperature thresholds. Gains correctly differentiate between e.g. preheat and soak at the same temperature.
- **Per-profile adaptive fine-tuning**: After each zone completes, `ZoneMetrics` (overshoot, steady error, oscillation amplitude, settling time) are evaluated and gains adjusted conservatively (±5%). Gains are saved to NVS per-zone per-recipe on zone transition and profile completion. Precedence resolved via `calibSeq` / `tuneSeq` monotonic counters.
- **Ziegler-Nichols base gains**: Calibration test now computes base Kp/Ki/Kd from deadtime and per-zone heating rates using the Ziegler-Nichols step-response method. These are written to all recipes when calibration is saved.
- **Precedence system**: `calibSeq` (global, incremented per calibration test) vs `tuneSeq` (per-recipe, set on fine-tune) resolves gain origin. Whichever action occurred last overrides — calibration test resets all recipes; subsequent profile fine-tunes take precedence per-recipe.
- **Integral management**: `resetIntegral()` called on every zone transition to prevent stale accumulation. Ki suppressed to zero when within 5°C of peak and rate-of-change < 0.5°C/s.
- **Cooldown forcing**: Heater output forced to 0% during cooldown stage regardless of PID output.
- **Recipe editor field 7**: Fine-tune enable/disable toggle (UP/DOWN to toggle, displayed as `Tune:ON/OFF` on the hold line).
- **Post-build auto-versioning**: `rename_firmware.py` now runs automatically as a CMake POST_BUILD step after every `idf.py build` — no manual invocation needed.

### Changed
- `AITuner::learn()` removed (replaced by structured per-zone `fineTuneZone()` evaluation)
- `AITuner::selectZone()` signature: `float setpoint` → `ReflowStage stage`
- `BresenhamPID::compute()` now uses filtered derivative (`_dFiltered`) and adds `_feedforward` to output
- `TemperatureReader::readSensors()` now applies EMA filter before returning temperature data
- `ProfileEngine::getRampRate()` added for feedforward target rate computation
- `ReflowRecipe` now includes `fineTuneEnabled` (bool) and `tuneSeq` (uint32_t)
- `PidGains` now has Ziegler-Nichols-computed defaults from calibration instead of hardcoded defaults
- Cooldown now uses named constant `COOLDOWN_DURATION_SEC` (60s) instead of inline literal
- `AITuner` repurposed: removed `_spatialDamping`, `_learningRate`, `_lastError`; added `ZoneMetrics` helpers
- `BresenhamPID` gains new methods: `setFeedforward()`, `resetIntegral()`, `getIntegral()`
- `TemperatureReader` gains: `resetFilters()`, `_tc1Filtered`, `_tc2Filtered`, `_filterInitialized`

### Removed
- `AITuner::learn()` — continuous online heuristic replaced by post-zone structured evaluation
- `_spatialDamping` modifier — gain scheduling is now deterministic per-stage lookups
- Raw unfiltered derivative in PID compute — replaced by filtered derivative
- Raw unfiltered temperature readings from `readSensors()` — EMA applied; faults still use raw

## [1.10.0] — 2026-06-01

### Added
- **Unit conversion system**: All temperature displays throughout the UI (running display, live plot, recipe editor, bake setup, calibration test, calibration info) automatically convert °C ↔ °F based on the user's selection in **Settings → Units**. Internal calculations remain in °C; display values and unit suffixes (`C`/`F`, `C/s`/`F/s`) update in real time. Added `toDisplayUnit()`, `toDisplayRate()`, `unitSuffix()`, `rateSuffix()` helpers to `DisplayRenderer`.
- **Live temperature graph during calibration test**: The profile calibration test screen now records temperature history and renders a real-time temperature-vs-time graph (24px tall, 0–280°C/536°F Y-axis) alongside phase, zone, power, current temperature, current/max rates, and elapsed time.
- **3-page "View Cal Info" screen** under Calibration submenu:
  - Page 0: Per-zone heater/cooling PID gains (Kp/Ki/Kd) for each recipe, scrollable via UP/DOWN
  - Page 1: Calibration test results — per-zone heating and cooling rates + heat/cool dead times
  - Page 2: Recipe temperature setpoints (preheat/soak/peak) and timing parameters, all in user-selected units
- `MENU_CALIB_INFO` menu screen enum added to SharedData.h

### Changed
- `DisplayRenderer` now has `_useFahrenheit` member set each UI cycle from `g_settings.useFahrenheit`
- `renderCalibTestRunning()` signature extended with `history` and `historyCount` parameters for live graph
- Calibration submenu extended to 3 items (TC Offset Info, Profile Cal Test, View Cal Info)
- `g_tempHistory` now populated during `STATE_CALIB_TEST` in `controlTask()`
- Recipe editor, bake setup, and calibration test running display now show temperatures in user-selected units

## [1.9.0] — 2026-05-31

### Changed
- Display driver migrated from SSD1306 (SPI OLED) to KS0108 (8-bit parallel GLCD) — matching T962A stock hardware
- Pinout redesigned: 12 pins allocated for LCD parallel bus (D0–D7, RS, E, CS1, CS2)
- Freed GPIO 18/23 from display SPI; resolved conflict with buzzer (GPIO 18) and I2C SCL (GPIO 23)
- All 5 front buttons moved to input-only pins (GPIO 34,36–39) to free output-capable pins for LCD bus
- Fan PWM moved to GPIO 0 (requires 10k external pull-up for safe boot)
- `main.cpp`: removed `spi_bus_initialize` and `driver/spi_master.h` include
- `DisplayRenderer.cpp`: uses `u8g2_Setup_ks0108_128x64_f` with `u8x8_byte_ks0108` instead of SSD1306 SPI setup
- `u8x8_esp32.c`: INIT now configures all 12 KS0108 pins (D0–D7, E, CS, DC, CS1, CS2) as outputs; removed SPI device dependency

### Hardware
- Display: 128x64 KS0108 GLCD (8-bit parallel 6800) via U8G2
- 25 of 26 usable GPIOs consumed; only free pin is GPIO 12 (dangerous/strapping)
- External 10k pull-ups required on GPIO 0, 34, 36–39
- LCD reset via hardware RC circuit (no GPIO)

## [1.8.0] — 2026-05-31

### Added
- Line frequency auto-detection at startup (50Hz/60Hz) via ZC interrupt timing
- U8G2 display driver integration as ESP-IDF component with custom SPI callbacks
- Splash screen shows firmware version + detected line frequency
- NVS persistence of measured ZC half-cycle period (`zcHalfCycUs` key)
- Full menu UI system: main menu (6 items), recipe list with scrolling, recipe editor (7 fields), settings, bake setup, calibration info screen
- Running display: stage name + elapsed time, setpoint/actual temps, heater/fan power bars, TC1/TC2 temps, mini temp bar
- Live plot toggle: full-screen temperature graph with setpoint dashed line
- E-stop screen with acknowledge-to-reset flow
- Menu navigation state machine in uiTask: UP/DOWN cursor, LEFT/RIGHT field edit, SELECT confirm
- Bake mode: creates constant-temp recipe from user-set temp + duration, runs as STATE_BAKING

### Changed
- Firmware version bumped to 1.8.0
- ZC half-cycle period and PID interval now measured dynamically instead of hardcoded
- `DisplayRenderer::splash()` now accepts version and frequency parameters
- `renderMainMenu()` signature: `MenuScreen` → `int cursor` for cleaner cursor tracking
- Removed unused `g_bakeSettings` global (bake config now lives in `s_editBake` navigation state)
- Fixed Python 3.5 compatibility in `rename_firmware.py` (replaced f-strings with `.format()`)

## [1.7.0] — 2026-05-31

### Added
- ESP-IDF v5.x native port from Arduino PlatformIO framework
- Dual-core FreeRTOS architecture: Core 0 (control ~2.13s), Core 1 (UI ~30ms)
- Custom ADS1015 I2C driver replacing Adafruit library dependency
- Direct I2C register access for ADS1015 configuration + conversion reads
- NVS flash persistence using `nvs_open`/`nvs_get`/`nvs_set` native API
- GPIO control via `gpio_set_direction`/`gpio_set_level`/`gpio_get_level`
- LEDC PWM configuration via `ledc_timer_config`/`ledc_channel_config`
- Zero-cross ISR via `gpio_install_isr_service` + `gpio_isr_handler_add`
- ESP-IDF CMake build system with custom partition table (NVS + OTA)
- `rename_firmware.py` post-build versioning script
- AGENTS.md, CHANGELOG.md, user_manual.md documentation

### Changed
- Entry point: `setup()` + `loop()` → `app_main()`
- Timing: `millis()` → `esp_timer_get_time() / 1000`
- Debug output: `Serial.printf()` → `ESP_LOGI()`
- String formatting: `itoa()` → `snprintf()`
- Delay: `delay()` → `vTaskDelay()`
- Math: `constrain()` → `fmaxf()`/`fminf()`
- Struct initialization: designated initializers → `= {}` + field assignment
- NVS key buffer: 16 → 24 bytes to prevent truncation warnings
- ISR callback signature: `void()` → `void(void*)` for ESP-IDF compatibility

### Removed
- Arduino.h dependency
- Adafruit ADS1X15 library dependency
- PlatformIO build system
- Arduino-style Preferences API

### Fixed
- `IRAM_ATTR` attribute placement in header declaration
- `int` → `int32_t` type for NVS API compatibility
- Missing `getCoolingOutput()` method reference

### Hardware
- ESP32 WROOM dual-core @ 240MHz
- 128x64 OLED SSD1306 (SPI) via U8G2
- ADS1015 12-bit I2C ADC (2x K-type thermocouples)
- Zero-cross SSR with Bresenham PID (256 half-cycles)
- T962A 5-key membrane + HW E-STOP
- System cooling fan PWM (25kHz)

### Safety
- Over-temp protection at 280°C
- Sensor fault detection (<5°C)
- Spatial delta detection (>45°C)
- Dedicated hardware E-STOP
