# Improvement Plan: T962A Reflow Oven Controller

- **Status:** approved 2026-12-31; progress is tracked in `Todo.md`
- **Date:** 2026-12-31
- **Baseline:** firmware v1.11.0, commit `9adf8bb`
- **Paths** are relative to `T962A_OvenController/` unless stated otherwise. Line numbers refer to the baseline commit; the sources have since been reformatted.

## 1. Summary

The project is sensibly split into modules, but **the firmware must not be connected to a mains-powered heater in its current state.** The E-STOP does not keep the heater off, the second thermocouple is never read, and the cooling logic is inverted. Several main features (repeat runs, peak hold, adaptive tuning) do not work either.

The existing host tests all pass, because they do not check these behaviours. The two CI runs on GitHub both failed.

Recommended order:

| Phase | Goal | Result |
|---|---|---|
| 0 | Reproducible build, green CI | Every later change is checked automatically |
| 1 | Safety | Heater is reliably off when it should be |
| 2 | Correct control and profile behaviour | A profile runs as programmed, every time |
| 3 | Data and user interface fixes | Settings persist and every screen is usable |
| 4 | Structure and test coverage | Code is easier to change safely |
| 5 | Hardware commissioning | First validated run on a real oven |
| 6 | Optional features | Only after phase 5 |

## 2. How the findings were checked

- **Reproduced:** ran the project's own source on the host with a small test harness.
- **Code:** established by reading the source; not executed.
- **Hardware:** depends on the actual wiring or parts, so someone must check it.

Nothing has been tested on an ESP32 or an oven.

## 3. Decisions needed

| # | Question | Recommendation |
|---|---|---|
| D1 | Which thermocouple amplifier is fitted, and does it have a reference offset? | Read the part marking and measure its output at a known temperature. See S5. |
| D2 | Which ESP32 module or board is used? | If it is a WROOM-32, reassign the F2 and F3 keys. See S6. |
| D3 | Can the E-STOP be wired normally closed, and also cut heater power directly? | Yes to both. Software should not be the only cutoff. |
| D4 | Should the cooling fan run during an E-STOP? | Yes for over-temperature. Off for a manual E-STOP, unless you prefer otherwise. |
| D5 | Should "Preheat Temp" affect the profile? It is currently ignored. | Yes: ramp to preheat, then rise to soak temperature during the soak stage. |
| D6 | Which licence should the project use? | Your choice. The bundled U8g2 licence text must be included in any case. |

## 4. Findings and proposed fixes

### Phase 0: Build and CI

| ID | Problem | Evidence | Fix |
|---|---|---|---|
| B1 | The CI firmware job fails with exit code 127 (command not found). Most likely `idf.py` is not on the path, because the ESP-IDF environment is never loaded. | CI run 27851487294; logs have expired | Source `$IDF_PATH/export.sh` in the job, or use Espressif's CI action |
| B2 | `rename_firmware.py` runs after the `.elf` is linked but before the `.bin` exists. A clean build fails, and an incremental build labels the **previous** firmware as the new one. | Reproduced with a clean build. In the existing local build, the "versioned" file is dated 15:02:12 and the real one 15:06:07 | Run it as a target that depends on the generated `.bin` |
| B3 | The custom partition table is not enabled, and `sdkconfig.defaults` is git-ignored, so the project configuration is not shared. | `sdkconfig:366`, root `.gitignore` | Commit an `sdkconfig.defaults` with target, flash size, partitions and watchdog settings |
| B4 | `partitions.csv` ends at 0x410000, past the end of a 4 MB flash chip. | `partitions.csv:7` | Shrink `nvs2` (currently unused) or remove it |
| B5 | ESP-IDF versions disagree: manifest `>=4.1`, lock file 5.2.2, CI 5.3. The I2C driver in use needs 5.2 or later. | `idf_component.yml`, `dependencies.lock`, `ci.yml` | Pin one 5.x version everywhere |
| B6 | The formatting check fails because `.clang-format` is invalid (a duplicate and a misspelled key). The `clang-format` version is not pinned either. | Reproduced with version 18.1.8 | Repair the file and pin the version, then reformat in a separate commit |

**Done when:** a clean checkout builds, CI is green, and the versioned `.bin` is identical to the build output.

### Phase 1: Safety

| ID | Problem | Evidence | Fix |
|---|---|---|---|
| S1 | **The heater turns back on after an E-STOP.** `emergencyStop()` sets the pins low but leaves the duty values, so the next zero-crossing interrupt turns the heater on again. It also stays on after the user acknowledges the stop, when nothing monitors temperature. | Reproduced: heater on for 256 of 256 half-cycles in both cases. `BresenhamPID.cpp:135`, `:144`, `:177` | Clear both duties in `emergencyStop()` and `reset()`, and make the interrupt check a latched stop flag |
| S2 | Heater power can be set while the E-STOP is active, and the two tasks can overwrite each other's state. Stopping a calibration can race with the control task and leave the heater at 100%. | Setter reproduced; race from code. `BresenhamPID.cpp:110`, `main.cpp:1083` | Give the control task sole ownership of outputs and state; the UI sends start, stop and acknowledge requests |
| S3 | **Thermocouple 2 is never read.** An overflow in the channel calculation selects channel 0 both times, so the sensor-difference check cannot work. | Reproduced: both channels produce `0xC360`. `ADS1015_Driver.cpp:15` | Use the correct channel codes (4 and 5 in the MUX field) |
| S4 | ADC readings can be stale or random. The 2 ms wait rounds to zero at the 100 Hz tick rate, and I2C errors are ignored, which returns uninitialised memory. | Wait reproduced; errors from code. `ADS1015_Driver.cpp:21`, `:28` | Poll the conversion-ready bit, return errors, and treat repeated failures as a fault |
| S5 | **Temperatures may read at half their real value.** The README names the AD8495, which outputs 5 mV/°C, but the code assumes 10 mV/°C. A displayed 230 °C would then really be about 460 °C. | Hardware (D1). `Config.h:42` | Set the sensitivity and offset for the fitted part, then verify against a reference probe |
| S6 | Keys F2 and F3 use GPIO 37 and 38, which are usually not broken out on ESP32 boards. | Hardware (D2). `Config.h:16` | Reassign the pins or specify a suitable module |
| S7 | The over-temperature check uses a slow filter (time constant about 13 s), so it lags by roughly 20 °C at a 1.5 °C/s ramp. It also checks the average, although the manual says any sensor. | Code. `TemperatureReader.cpp:5`, `main.cpp:519` | Check each sensor with little or no filtering; use a faster filter for control |
| S8 | Temperature is only monitored during a run or calibration, not in the menu or E-STOP states. | Code. `main.cpp:370`, `:512` | Monitor in every state, and refuse to start or clear a fault while it persists |
| S9 | There is no protection against a stuck heater relay, a detached sensor, or lost zero-crossing pulses. If pulses stop while the output is high, it stays high. | Code | Add checks for "heating but no rise" and "rising while off", plus a zero-crossing timeout that forces outputs low |
| S10 | The control task is not covered by the watchdog. | Code; `sdkconfig` | Register both tasks and reset on timeout, with outputs off at boot |
| S11 | The E-STOP is only polled by the low-priority UI task. A broken wire goes unnoticed, and a button already held at power-up is ignored. | Code. `main.cpp:651`, `ButtonDebouncer.cpp:11` | Use an interrupt plus a level check, and require release before clearing. Wire as in D3 |
| S12 | GPIO 34–39 have no internal pull-ups, and the changelog's list of external pull-ups omits GPIO 35, the E-STOP. | Code and docs | Document pull-ups for all six inputs, and pull-downs on both SSR outputs |
| S13 | Recipes can be set to 280 °C, which is also the trip limit. | Code. `main.cpp:781`, `Config.h:57` | Keep a margin between the highest setpoint and the trip point |
| S14 | An S press during a run stays queued. When the run ends, the recipe list is still selected, so the press starts another run with nobody at the oven. Added after approval, found while fixing S1. | Code. `main.cpp:755`, `:1068` | Discard key presses that have no function during a run |

**Done when:** tests prove both outputs stay off after every stop, fault and acknowledge, and each sensor failure leads to a safe state.

### Phase 2: Control and profile behaviour

| ID | Problem | Evidence | Fix |
|---|---|---|---|
| C1 | **Only the first run after power-up works properly.** Elapsed time is never reset, so later runs start partway through or finish at once. | Code. `main.cpp:602`, `:759`, `:878` | Reset all run state in one `startRun()` function |
| C2 | **Cooling is inverted:** the fan runs when the oven is too cold and stops when it is too hot. | Reproduced: output 1.00 when 100 °C too cold, 0.00 when 50 °C too hot. `BresenhamPID.cpp:87` | Correct the sign and prevent heating and cooling at the same time |
| C3 | The fan is always off during cooldown, because switching the heater off also clears the cooling output. | Code. `main.cpp:592` | Drive cooling explicitly during cooldown |
| C4 | The system fan PWM is configured but its duty is never raised above zero. | Code. `main.cpp:1165` | Define when the fan runs and implement it |
| C5 | **The peak hold is skipped.** The hold period is treated as cooldown, which turns the heater off. | Reproduced: at t=200 s the setpoint is 220 °C but the stage is COOLDOWN. `ProfileEngine.cpp:75` | Add a hold stage |
| C6 | Profile time runs slow, because each cycle drops the fraction of a second. At 50 Hz, a 90 s ramp takes about 109 s. | Code. `main.cpp:602` | Use the real clock. Fix together with C7 |
| C7 | Mains frequency reads about 5% high, because 20 pulses are divided by 20 instead of 19 intervals. | Reproduced: 50 Hz reads as 52.6 Hz. `BresenhamPID.cpp:173` | Divide by the number of intervals, and reject implausible values |
| C8 | Heater control is effectively on/off: with the default gain, an error of 0.5 °C gives full power. The integral limit is far too large for a 0–1 output. | Code. `BresenhamPID.cpp:77`, `main.cpp:702` | Rescale the gains, limit the integral by output, and use the derivative of temperature |
| C9 | **Adaptive tuning is never kept.** It changes a copy of the recipe, but the original is what gets saved. | Code. `ProfileEngine.cpp:12`, `main.cpp:546` | Write results back to the source recipe, once, after a successful run |
| C10 | Tuning judges overshoot against the setpoint at the start of a stage, so every ramp looks like a large overshoot. | Code. `main.cpp:560`, `AITuner.cpp:91` | Compare with the current setpoint. Keep tuning off by default until validated |
| C11 | Calibration results are indexed by temperature band but used by profile stage. | Code. `main.cpp:260`, `:583`, `AITuner.cpp:9` | Use one zone definition throughout |
| C12 | Measured cooling rates are always ignored, because they are negative and the code tests for positive values. Heating dead time is used for cooling too. | Code. `main.cpp:114` | Use magnitudes and the cooling dead time |
| C13 | The calibration cooling timeout compares run time with time since power-up. Cancelling a calibration also discards the previous results. | Code. `main.cpp:466`, `:978` | Use one time base, and replace results only when saved |
| C14 | The "Bresenham" output is one continuous block per 2.5 s window, not evenly spread pulses. | Code. `BresenhamPID.cpp:183` | Implement real distribution, preferably in full mains cycles |

**Done when:** a simulated oven completes the same profile repeatedly with correct timing, hold, cooldown and tracking.

### Phase 3: Data and user interface

| ID | Problem | Evidence | Fix |
|---|---|---|---|
| U1 | **Soak time is not saved.** It is 0 after a restart. | Code. `main.cpp:127`, `:206` | Save it; store each recipe as one versioned record with a checksum and migrate old data |
| U2 | Stored values are not range-checked, and save errors are ignored. | Code | Validate on load and tell the user if saving fails |
| U3 | The buzzer stays on after the "complete" and "error" patterns, and after an E-STOP is acknowledged. | Patterns reproduced; E-STOP from code. `Buzzer.cpp:43`, `main.cpp:1110` | Always switch it off at the end of a pattern and on acknowledge |
| U4 | The UI task starts before the display is initialised, which may crash at boot. The splash screen can also be overwritten at once. | Code. `main.cpp:1203` | Initialise the display first |
| U5 | Max Bake cannot be selected, because the settings cursor never moves. | Code. `main.cpp:54`, `:890` | Add field navigation |
| U6 | The thermocouple offset screen says "press S to zero" but does nothing. | Code. `main.cpp:947` | Implement offset adjustment |
| U7 | A run can only be ended with the E-STOP. | Code. `main.cpp:1068` | Add a normal stop that moves to cooldown |
| U8 | The plot freezes after 480 samples (about 20 minutes), although it is documented as rolling. | Code. `main.cpp:622` | Use a ring buffer |
| U9 | Some text falls outside the 128×64 screen, including the "[S]Save" hint. | Code. `DisplayRenderer.cpp:434`, `:497` | Rework the calibration screens |
| U10 | The heater bar leaves out feedforward, so it can show 0% at 50% power. | Reproduced. `BresenhamPID.cpp:132` | Report the applied power |
| U11 | The fault screen does not say what went wrong. | Code. `DisplayRenderer.cpp:512` | Show the cause and the readings |
| U12 | Recipes cannot be renamed or deleted, and a full list discards a new recipe silently. | Code. `main.cpp:821` | Add rename, delete and a "list full" message |

### Phase 4: Structure, tests and documentation

| ID | Improvement |
|---|---|
| Q1 | Split `main.cpp` (1,218 lines) into control, calibration, UI and storage modules. |
| Q2 | Replace shared global variables with messages between the two tasks, completing the S2 work. |
| Q3 | Put hardware access behind small interfaces so safety and control logic can be tested on a computer. |
| Q4 | Strengthen weak tests. For example, the cooling test accepts any value from 0 to 1, so it passes with cooling inverted. |
| Q5 | Add tests for the ADC driver, storage, buzzer, buttons and state changes, plus a simple thermal simulation. |
| Q6 | Remove unused code, and run `clang-tidy` in CI. |
| Q7 | Correct the README and manual to match real behaviour. Keep one README instead of two near-identical copies. |
| Q8 | Add a project licence and the U8g2 licence text. |

Each bug fix in phases 1–3 should include its own regression test; phase 4 is for the wider gaps.

### Phase 5: Hardware commissioning

Each step must pass before the next:

1. Heater disconnected: check pins, display, keys, sensors and zero-crossing signal.
2. Low-voltage lamp instead of the heater: check power output, E-STOP, watchdog reset and every fault.
3. Compare both thermocouples with an independent reference probe.
4. Supervised low-temperature run with an independent thermal cutoff fitted.
5. Calibration, then a full profile on a scrap board, recording the results.

### Phase 6: Optional features

- Serial or CSV logging of runs
- Built-in leaded and lead-free starter recipes
- Wi-Fi monitoring and over-the-air updates (the partition table already reserves two slots)

## 5. Out of scope

- The PlatformIO port described in `PortingPlan.md`. It would carry over these bugs, so fix them first.
- `AGENTS.md`, `LESSONS.md` and `PROJECTS.md`, as requested.

## 6. After approval

1. Create `Todo.md` with one entry per ID above, and update it with every change.
2. Work through the phases in order, in small commits, starting with phase 0 and S1.
3. Record user-visible changes in `CHANGELOG.md`. Release phases 1–2 as a new version, still marked as untested on hardware until phase 5 is complete.

## References

- [AD8495 product page, Analog Devices](https://www.analog.com/en/products/ad8495.html) (5 mV/°C output)
- [ESP32 notes, RIOT OS](https://doc.riot-os.org/group__cpu__esp32__esp32.html) (GPIO 37 and 38 usually not broken out)
- [ESP32 pin list](https://www.waveshare.com/w/upload/8/86/Esp32_chip_pin_list_en.pdf) (GPIO 34–39 have no internal pull-ups)
