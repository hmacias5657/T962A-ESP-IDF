# T962A Reflow Oven Controller (ESP-IDF)

ESP32 firmware that replaces the controller of a T962A reflow oven. It follows a temperature profile with two thermocouples, measures how the oven behaves, and stops when something goes wrong.

> **⚠️ Not tested on hardware yet. Do not connect the heater to mains power.** The firmware is tested only on a computer, with a simulated oven and display. [Todo.md](Todo.md) lists the hardware checks that must come first.

## Features

- **Reflow profiles** with ramp, soak, reflow, hold and cooldown. The profile waits if the oven cannot keep up. Up to 10 recipes can be created, edited, renamed and deleted on the display.
- **Bake mode** at 25–270 °C for up to 999 minutes.
- **Calibration test** that measures heating and cooling rates and delays, and sets the control gains and profile times of all recipes.
- **Fine-tuning** (optional, off by default): adjusts the gains by a few percent after each completed run.
- **Thermocouple offsets** of up to ±20 °C, set while watching the current reading.
- **Live temperature graph** and readings in °C or °F.
- **Mains frequency** of 50 or 60 Hz, detected at startup.

### Safety checks

The oven stops, and stays off until the user acknowledges it, in these cases:

- E-STOP button pressed, or its wire broken
- either sensor above 290 °C
- a sensor fault, or sensors that differ by more than 45 °C
- the temperature rises although the heater is off
- the temperature does not rise at full power, or the oven is too slow for the profile
- the mains signal is lost
- the firmware crashed or stopped responding

These checks are software, and software cannot switch off a failed heater relay. The E-STOP button therefore needs a second contact that cuts the heater power through a contactor. Also use an independent thermal cutoff. The [user manual](T962A_OvenController/user_manual.md) explains the wiring.

## Hardware

| Part | Type |
|---|---|
| Controller | ESP32-WROOM-32 or WROOM-32U development board with at least 4 MB of flash |
| Display | KS0108 graphic LCD, 128×64, 8-bit parallel |
| Thermocouples | 2 × type K with AD8495 amplifier boards |
| A/D converter | ADS1015 (I2C) |
| Heater and oven fan | One solid-state relay (SSR) each |
| Mains signal | Zero-crossing detector |
| Keys | T962A membrane keypad (F1–F4, S) |
| E-STOP | Latching button with two normally closed contacts, and a contactor for the heater |

The [user manual](T962A_OvenController/user_manual.md) has the wiring table. It also explains how to measure the offset of the AD8495 boards, which **must** match `TC_AMP_OFFSET_V` in `Config.h`. Use the [first power-up checklist](T962A_OvenController/commissioning_checklist.md) before connecting the heater.

## Build and flash

You need ESP-IDF 5.2.x, version 5.2.2 or later. CI uses 5.2.2.

```bash
cd T962A_OvenController
idf.py set-target esp32
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

The project settings are in `sdkconfig.defaults`. A local `sdkconfig` takes precedence, so run `idf.py set-target esp32` again after the defaults change. This also clears the build directory.

Each build also creates `OvenController_v<version>.bin` and a copy with the build time in its name. The version is set in `main/Config.h`.

## Tests

The tests need only CMake and a C++ compiler. They run the whole firmware except `main.cpp` with a simulated oven, keys, display and flash memory:

```bash
cd T962A_OvenController/test
cmake -B build && cmake --build build --parallel
ctest --test-dir build --output-on-failure --parallel 4
```

CI builds the firmware, runs the tests, and checks the code with `clang-format` and `clang-tidy`.

## How it works

Two tasks run on separate cores and exchange only messages (`OvenLink.h`):

- **Control task** (`OvenControl`): reads and checks the temperatures about five times a second, follows the profile, and sets the heater and fan power every 2.1 s (60 Hz) or 2.6 s (50 Hz).
- **UI task** (`OvenUi`): keys, menus, display and buzzer. It also owns the recipes and settings.

An interrupt at each zero crossing switches the outputs in full mains cycles, spread evenly. The E-STOP button has its own interrupt, which blocks the outputs without waiting for a task.

```
Hardware/Reflow_Oven_Prototype/  # KiCad schematic of the through-hole prototype, PDF, parts list
T962A_OvenController/
├── user_manual.md              # Wiring, operation and troubleshooting
├── commissioning_checklist.md  # First power-up, step by step
├── CHANGELOG.md
├── sdkconfig.defaults          # Project settings
├── partitions.csv              # Flash layout
├── rename_firmware.py          # Adds the version to the firmware file name
├── main/
│   ├── main.cpp                # Startup, the two tasks and the queues between them
│   ├── Config.h                # Pins, limits and constants
│   ├── SharedData.h            # Common data types
│   ├── OvenLink.h              # Messages between the tasks
│   ├── OvenControl.*           # Runs, calibration and stops
│   ├── SafetyMonitor.*         # Decides when everything must stop
│   ├── ProfileEngine.*         # Setpoint, stages and profile clock
│   ├── BresenhamPID.*          # Controller, output pulses and stop latch
│   ├── TemperatureReader.*     # Scaling, filtering and faults
│   ├── ADS1015_Driver.*        # A/D converter
│   ├── CalibrationTest.*       # Measures the oven
│   ├── AITuner.*               # Gains from a calibration, fine-tuning
│   ├── RecipeCalibration.*     # Applies a calibration to the recipes
│   ├── OvenUi.*                # Menus and keys
│   ├── DisplayRenderer.*       # Screens
│   ├── TempHistory.h           # Data for the graph
│   ├── ButtonDebouncer.*, Buzzer.*
│   ├── RecipeList.*            # Create, rename and delete
│   ├── RecipeRecord.*          # Stored format with checksum
│   └── Storage.*               # Flash memory
├── test/                       # Tests and simulations
└── components/u8g2/            # Display library U8g2 2.36.19, with an ESP32 pin driver
```

## Background

This is a rewrite of an earlier Arduino (PlatformIO) controller for ESP-IDF, without Arduino libraries. [PLAN.md](PLAN.md) explains the current improvements.

## Licence

This project is available under the [MIT licence](LICENSE).

The display library U8g2 in `components/u8g2` keeps its own [BSD licence](T962A_OvenController/components/u8g2/LICENSE). The fonts that come with it have various licences; the firmware uses only `u8g2_font_5x7_tr`, which is in the public domain. If you distribute the compiled firmware, include both licence texts.
