# Todo: T962A Reflow Oven Controller

Progress on [PLAN.md](PLAN.md), where each ID is explained. Update this file with every change.

**Last updated:** 2026-12-31

**Do not connect the heater to mains power until phases 1, 2 and 5 are complete.**

`[ ]` open · `[~]` in progress · `[x]` done and checked

## Decisions needed

- [x] **D1** Thermocouple amplifier: two Chiffonade AD8495 modules with a HiLetgo ADS1015 module (user decision). The seller does not state the offset, so measure it (H3)
- [x] **D2** Board: ESP32-WROOM-32U development board with external antenna (user decision), so that Wi-Fi/Bluetooth can be used later (O3). Same pins as the WROOM-32
- [x] **D9** Oven model: 120 V (user decision). Heater resistance 8.7 Ω (measured by the user): 13.8 A, about 1650 W. Ratings in the manual are for this value. The cooling fan is an AC fan (confirmed by the user); its voltage and current are still to be read from the label, to size its SSR. Heater to case: OL (measured by the user)
- [x] **D8** Pins: F2 to GPIO 5, F3 to GPIO 0, LCD D7 to GPIO 12; system fan always on
- [x] **D3** E-STOP: normally closed (user decision). Recommended wiring with a second contact that cuts the heater power through a contactor is in the user manual
- [x] **D4** The fan stays off during an E-STOP (user decision)
- [x] **D5** "Preheat Temp" is used: ramp to preheat, then rise to soak temperature (user decision)
- [x] **D6** Project licence: MIT

## Phase 0: Build and CI

- [x] **B1** Load the ESP-IDF environment in CI, with a pinned component manager
- [x] **B2** Create the versioned firmware from the finished binary
- [x] **B3** Commit `sdkconfig.defaults` (reset on watchdog timeout follows with S10)
- [x] **B4** Fit the partition table in 4 MB of flash
- [x] **B5** Pin ESP-IDF 5.2.x everywhere
- [x] **B6** Repair and pin formatting, reformat sources

## Phase 1: Safety

- [x] **S1** Keep outputs off after E-STOP, fault and acknowledge (host-tested; hardware check in H2)
- [x] **S2** Make the control task sole owner of outputs and state. Only the E-STOP acts directly, so that it is not delayed
- [x] **S3** Read thermocouple 2 from the correct ADC channel
- [x] **S4** Wait for ADC conversion and handle I2C errors
- [x] **S5** Correct thermocouple scaling and offset for the AD8495 (1.25 V assumed; measure the real modules in H3)
- [x] **S6** Reassign keys F2 and F3 (check LCD D7 at power-up in H1)
- [x] **S7** Check over-temperature per sensor with little filtering
- [x] **S8** Monitor temperature in every state
- [x] **S9** Detect stuck heater, detached sensor and lost zero-crossing (limits are estimates; tune in H4)
- [x] **S10** Watchdog for both tasks, with reset on timeout (compiled and reviewed only; test in H2)
- [x] **S11** Interrupt-driven, normally closed E-STOP that needs release before clearing (host-tested; hardware check in H1 and H2)
- [x] **S12** Document external pull-ups and SSR pull-downs
- [x] **S13** Keep a margin between maximum setpoint and trip limit
- [x] **S14** Discard S presses made during a run, so they cannot start another one (compiled and reviewed only)

## Phase 2: Control and profile behaviour

- [x] **C1** Reset all run state at the start of every run
- [x] **C2** Correct the inverted cooling output
- [x] **C3** Run cooling during cooldown
- [x] **C4** System fan: wired to run continuously, unused control code removed
- [x] **C5** Add a hold stage at peak
- [x] **C6** Use the real clock for profile time
- [x] **C7** Correct the mains frequency measurement
- [x] **C8** Rescale PID gains and integral limit (chosen in simulation; check in H4 and H5)
- [x] **C9** Save adaptive tuning results to the source recipe
- [x] **C10** Judge overshoot against the current setpoint
- [x] **C11** Use one zone definition throughout
- [x] **C12** Use measured cooling rates and cooling dead time
- [x] **C13** Correct calibration timeout and keep old results on cancel
- [x] **C14** Distribute heater pulses evenly (check that the fan runs well this way in H1)
- [x] **C15** Pause the profile clock until the oven reaches the temperature; stop after a time limit (tune in H5)
- [x] **D5** Apply the decision on preheat temperature

## Phase 3: Data and user interface

- [x] **U1** Save soak time; use versioned recipe records
- [x] **U2** Validate stored values and report save errors
- [x] **U3** Switch the buzzer off after patterns and on acknowledge
- [x] **U4** Initialise the display before starting the UI task
- [x] **U5** Make Max Bake selectable
- [x] **U6** Implement thermocouple offset adjustment
- [x] **U7** Add a normal way to stop a run
- [x] **U8** Make the temperature plot roll
- [x] **U9** Fit all text on the screen
- [x] **U10** Show applied heater power, including feedforward
- [x] **U11** Show the cause on the fault screen
- [x] **U12** Rename and delete recipes; "list full" message
- [x] **U13** Fix the display driver: same data layout in library and firmware, LCD pins set as outputs (found while testing U9)

## Phase 4: Structure, tests and documentation

- [x] **Q1** Split `main.cpp` into modules
- [x] **Q2** Replace shared globals with messages between tasks
- [x] **Q3** Put hardware access behind interfaces
- [x] **Q4** Strengthen weak tests
- [x] **Q5** Add missing tests and a thermal simulation
- [x] **Q6** Remove unused code; run `clang-tidy` in CI
- [x] **Q7** Correct the README and manual; keep one README
- [x] **Q8** Add project licence and U8g2 licence text

## Phase 5: Hardware commissioning

H1, H2 and the offset in H3 are covered step by step in [commissioning_checklist.md](T962A_OvenController/commissioning_checklist.md).

- [ ] **H1** Heater disconnected: pins, display, keys, sensors, zero-crossing
- [ ] **H7** Build the through-hole prototype from `Hardware/Reflow_Oven_Prototype`. Schematic done; before wiring, compare the ESP32 board, the modules and the original plugs with it
- [ ] **H6** Mains-side corrections before line voltage is used: protective earth (chassis to plug earth 0 Ω, measured by the user; door and removable panels still to be checked), switch for line and neutral, parts for at least 15 A, zero-crossing detector added (the original board has none), separate 12 V and 5 V supply (the original transformer, 110 V to 9 V AC and 5 W, is only for the detector)
- [ ] **H2** Lamp instead of the heater, first at 24 V, then at line voltage (120 V): power output, E-STOP, watchdog, faults, lost mains signal
- [ ] **D7** Confirm that the oven and the thermal cutoff suit the 290 °C stop; compare board and sensor temperatures, then review the 270 °C limit
- [ ] **H3** Measure the offset of both AD8495 modules, then compare thermocouples with a reference probe
- [ ] **H4** Supervised low-temperature run with independent thermal cutoff; tune the stuck-heater and no-heating limits
- [ ] **H5** Calibration and full profile on a scrap board

## Phase 6: Optional

- [ ] **O1** Serial or CSV run logging
- [ ] **O2** Built-in starter recipes
- [ ] **O3** Wi-Fi/Bluetooth setup, monitoring and over-the-air updates

## Log

| Date | Change | Checks |
|---|---|---|
| 2026-12-31 | Phase 0: build, partitions, ESP-IDF version, CI and formatting | Clean and incremental builds pass with ESP-IDF 5.2.2; versioned files match the build output; 3 of 3 host test programs pass; format check passes; all CI jobs pass (run 53042735495) |
| 2026-12-31 | User manual: added safety warning and known issues, corrected wrong instructions (part of Q7) | Compared with the source code |
| 2026-12-31 | S1: latched stop, outputs off when idle, stale S press no longer acknowledges a stop | Firmware builds; 7 new stop tests pass and fail when the fix is removed; `main.cpp` changes reviewed and compiled only |
| 2026-12-31 | S3, S4: correct ADC channel, wait for conversion, retry, fault on failure. S14: discard queued key presses | Firmware builds; 11 new tests with a simulated ADS1015 pass and fail when the fixes are removed; S14 compiled and reviewed only |
| 2026-12-31 | S7, S8: unfiltered per-sensor check in every state, start and acknowledge blocked while unsafe, sampling about 5 times a second | Firmware builds; 7 new tests pass and fail when the rules are removed; control and UI task changes compiled and reviewed only |
| 2026-12-31 | S13: setpoints limited to 270 °C and over-temperature stop raised to 290 °C (user decision); limit applied in the editor, bake mode, stored recipes, calibration and at run start | Firmware builds; 4 new tests pass, and fail when the limit is removed; menu and calibration changes compiled and reviewed only |
| 2026-12-31 | S5, S6, S12, C4: AD8495 scaling, pins for ESP32-WROOM-32, wiring table, system fan control removed | Firmware builds; 6 new tests for scaling and pins pass; not checked on hardware |
| 2026-12-31 | S9, S10: stuck heater, missing temperature rise, lost mains signal, watchdog, restart lock, stop reason on the display; display initialised before the tasks start | Firmware builds; 12 new tests pass and fail when the checks are removed; watchdog, restart and display changes compiled and reviewed only |
| 2026-12-31 | C1, C2, C3, C5, C6, C7: run start, cooling direction, cooldown fan, hold stage, real-time clock, mains frequency; cooldown extended until below 100 °C | Firmware builds; 12 new tests pass and fail when the fixes are removed; changes in `main.cpp` compiled and reviewed only |
| 2026-12-31 | C8, C14, D5: gains in percent, no integral build-up, pulses spread in full cycles, SIMC calibration rule, preheat temperature used | Firmware builds; new unit tests and simulated-oven tests pass and fail when the changes are removed; not checked on hardware |
| 2026-12-31 | C9 to C13, C15: profile waits for the oven, tuning rules and saving, calibration in its own class, lookup by temperature | Firmware builds; new unit and simulated-oven tests pass and fail when the changes are removed; saving, menus and display in `main.cpp` compiled and reviewed only |
| 2026-12-31 | U1, U2, U3, U5, U7, U8, U11 and part of U12: recipe records with checksum and automatic conversion, checked settings, save errors shown, buzzer, Max Bake, stop with S, rolling graph, temperatures on the stop screen. U4 and U10 were done earlier | Firmware builds; 8 of 8 host test programs pass; new tests fail when the fixes are removed; conversion, saving, menus and display in `main.cpp` compiled and reviewed only |
| 2026-12-31 | U6, U9, U12, U13: thermocouple offsets, layouts that fit, rename and delete, key repeat, display driver faults | Firmware builds; 11 of 11 host test programs pass, including all screens on a simulated KS0108; new tests fail when the fixes are removed; menu handling in `main.cpp` compiled and reviewed only; not tried on a real display |
| 2026-12-31 | Q1, Q2, Q3, Q5, rest of S2: `main.cpp` split into control, user interface and storage; tasks exchange messages; an acknowledgement applies only to the stop that was seen | Firmware builds; 13 of 13 host test programs pass, now including runs, bake, calibration, faults, E-STOP, menus and saving with a simulated oven; new tests fail when the code is broken; task switching in `main.cpp` only compiled and reviewed |
| 2026-12-31 | Q4, Q6, Q7: stronger tests and two new test programs, unused code removed, `clang-tidy` in CI, one corrected README, corrected manual | Firmware builds; 15 of 15 host test programs pass; `clang-tidy` reports nothing and fails on a planted fault; 481 small faults that the old tests missed were tried again and about half are now caught, most of the others have no real effect; the new CI job has not run on GitHub yet |
| 2026-12-31 | D6, Q8: MIT licence, U8g2 licence text | Text only; U8g2 licence copied from its repository |
| 2026-12-31 | D3, D4, S11: normally closed E-STOP with its own interrupt, release needed before acknowledging, fan stays off; first power-up checklist | Firmware builds; 15 of 15 host test programs pass; 8 of 8 versions with broken button code are caught; `clang-tidy` and format check pass; checklist readings taken from the firmware with a simulated oven where possible; not checked on hardware |
| 2026-12-31 | D9: ratings for the 120 V model in the manual, checklist adapted | Text only; 1500 W taken from seller data, not from the type plate |
| 2026-12-31 | Ratings in the manual changed from the assumed 1500 W to the measured 8.7 Ω | Recalculated; text only |
| 2026-12-31 | Manual and checklist: connectors, contrast, earth, zero-crossing detector and SSR driver, from a schematic of the 220 V version | Compared with the schematic; the detector and driver circuits have not been built; the 120 V version may differ |
| 2026-12-31 | Manual: separate controller supply, because the original 5 W transformer is too small; larger resistor in the detector | Calculated; text only |
| 2027-01-01 | KiCad schematic of the through-hole prototype, with original display and keypad connectors, H11L1 detector, 12 V input with 5 V converter, and external zero-crossing SSRs; manual and checklist adapted | KiCad rule check reports nothing; all 72 nets compared with `Config.h` and the original connectors; not built |
| 2027-01-01 | Schematic 0.3: Schottky diode instead of the USB jumper, converter set to 5.25 V; display and buzzer also work from USB, the SSR outputs do not (user decisions); manual and checklist adapted | KiCad rule check reports nothing; all 72 nets compared; second diode confirmed in the Espressif schematic; not built |
