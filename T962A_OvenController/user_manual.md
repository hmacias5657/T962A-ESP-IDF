# User Manual — OvenController v1.11.0

## Overview

The OvenController replaces the controller of a T962A reflow oven. It runs programmable reflow profiles and bakes, shows the temperatures live, and stops when it finds a fault.

## Safety Warning and Known Issues

> **Do not connect the heater to mains power with this firmware version.** It has not been tested on a real oven, only on a computer with a simulated one, and the open points below remain.

These problems are known in the current development version. v1.11.0 and earlier also have a serious E-STOP fault: the heater can switch back on after a stop. Fixes are tracked in `Todo.md` at the root of the repository.

| Area | What happens now |
|------|------------------|
| E-STOP | Tested on a computer only. The controller cannot switch off a failed SSR, so the button must also cut the heater power directly; see **E-STOP button** under Wiring. **In an emergency, disconnect mains power.** |
| Temperature scale | Set for AD8495 boards with a 1.25 V offset, but not yet checked on hardware. Measure the offset of your boards first; see **Checking the thermocouple modules**. |
| Safety check limits | The limits for a stuck heater, missing temperature rise and lost mains signal are estimates that have not been tried on an oven. They may need adjusting in `main/Config.h`. |
| Temperature control | The gains were chosen on simulated ovens and still need checking on a real one. In simulation the peak was exceeded by up to 7°C. |
| Fine-tuning | Not yet tried on a real oven, so it is off for new recipes. |
| Display | The driver had faults that could stop the display from working at all. They are corrected and tested with a simulated display, but not yet on a real one. |

## Hardware Overview

### Front Panel Controls
| Button | Function |
|--------|----------|
| F1 (UP) | Navigate up / increase value; hold to repeat |
| F2 (DOWN) | Navigate down / decrease value; hold to repeat |
| F3 (LEFT) | Back / cancel; switches view during a run |
| F4 (RIGHT) | Next field; switches view during a run |
| S (SELECT/START) | Confirm selection / start reflow; press twice to stop a run |
| E-STOP | Emergency stop: heater and fan off |

### Display
- 128x64 GLCD screen (KS0108) with multi-page menu system
- Splash screen on boot shows firmware version + detected line frequency (50Hz or 60Hz)
- Live plot during reflow (280°C range)

## Wiring

The complete circuit of the through-hole prototype is in `Hardware/Reflow_Oven_Prototype`, as a KiCad project and as a [PDF](../Hardware/Reflow_Oven_Prototype/Reflow_Oven_Prototype.pdf). It has not been built yet. Sheet 2 shows the mains wiring.

For ESP32-WROOM-32 development boards, including the WROOM-32U with external antenna. All signals are 3.3V.

| Signal | GPIO | External resistor |
|--------|------|-------------------|
| F1 (UP) | 36 | 10k to 3.3V |
| F2 (DOWN) | 5 | None |
| F3 (LEFT) | 0 | None on most boards, which already have one |
| F4 (RIGHT) | 39 | 10k to 3.3V |
| S (SELECT) | 34 | 10k to 3.3V |
| E-STOP | 35 | 10k to 3.3V (required), 100 nF to GND recommended |
| Zero-crossing input | 4 | 10k to 3.3V; see **Using parts of the original oven** for a detector |
| Heater SSR | 16 | 10k to GND, so that it stays off while the ESP32 starts |
| Cooling fan SSR | 17 | 10k to GND, for the same reason |
| Buzzer | 18 | Through a transistor if it is a 5V buzzer |
| I2C SDA / SCL (ADS1015) | 22 / 23 | Usually on the ADS1015 board |
| LCD D0–D7 | 25, 26, 27, 32, 33, 19, 21, 12 | None; see below for D7 |
| LCD RS / E / CS1 / CS2 | 14 / 2 / 15 / 13 | None |

- **Keys** connect the pin to GND when pressed. The **E-STOP** works the other way round; see below.
- **F3 is on the BOOT pin.** Do not hold F3 (or the board's BOOT button) while switching on, or the ESP32 starts in programming mode and the display stays blank. Switch off and on again to recover.
- **LCD D7 is on GPIO 12, which must be low at power-up.** Before connecting the ESP32, power the display and measure D7 against GND. It must not be pulled high. Connect the display's R/W pin to GND so that it never drives the data lines.
- **System fan:** the small fan for the electronics, 12V DC in the original oven. Connect it directly to its supply so that it always runs. The controller does not switch it.
- **Thermocouples:** TC1 amplifier output to ADS1015 A0, TC2 to A1. Power the amplifiers and the ADS1015 from 3.3V, not 5V: the ESP32 inputs do not tolerate 5V. Connect the ADS1015 ADDR pin to GND, which selects the address 0x48 that the firmware uses.

### 5 V supply and USB

A Schottky diode (1N5822) connects the 5 V supply to the 5V pin of the ESP32 board, with the stripe towards the ESP32. It keeps USB power out of the supply. The ESP32-DevKitC V4 has a second diode that keeps the supply out of the computer. Together they allow USB and the 12 V supply to be connected at the same time. Some other boards do not have the second diode; the [first power-up checklist](commissioning_checklist.md) shows how to test for it.

- Set the step-down converter to **5.25 V** before connecting anything to it. The diode takes about 0.35 V, so the ESP32 board, the display and the buzzer get about 4.9 V.
- Connect the 5 V side of the display and the buzzer to the 5V pin of the ESP32 board, after the diode. They then also work with USB alone, which makes setting up easier.
- Connect the SSR outputs before the diode. With USB alone they have no power, so the heater and the fan cannot be switched on.

### E-STOP button

Use a latching emergency stop button with **two normally closed contacts**:

1. **Signal contact:** between GPIO 35 and GND. Pressing the button opens it. A broken wire or a loose plug does the same, so it also stops the oven. This only works with the 10k resistor to 3.3V.
2. **Power contact:** in series with the coil of a contactor that feeds the heater SSR. Pressing the button then cuts the heater power, even if the controller or the SSR has failed. Put the independent thermal cutoff in the same circuit. The contactor must suit the heater's current, and the contact the coil's voltage.

Connect the controller supply and the zero-crossing detector before the contactor, so that the display keeps working during a stop. Mains wiring must be done by someone qualified for it.

Releasing the button closes the contactor again. The controller keeps the SSR off until you acknowledge the stop, but it cannot do that with a failed SSR. After "HEATER STUCK ON", disconnect mains power before releasing the button.

A button with a normally open contact does not work with this firmware: the controller then shows "E-STOP pressed" all the time.

Before the first use, go through the [first power-up checklist](commissioning_checklist.md).

### Using parts of the original oven

This section is based on a schematic of the **220 V** version (bankras.org, revision 0.2). The 120 V version may differ, so check each point on your oven before connecting anything.

- **Protective earth:** in the original oven, paint can insulate the earth connection from the case. Remove the paint under the earth screw, use a toothed washer, and check every metal panel (see the checklist).
- **Mains switch:** the original switch disconnects only the line wire, not neutral. Have it rewired so that it switches both.
- **Mains inlet, cable, switch and fuse** must be rated for at least 15 A. Many inlets of this type are made for only 10 A.
- **Zero-crossing detector:** the original board has none, so one must be added. See below.
- **Heater SSR:** the original board controls the heater through a 5V two-pin connector, so the oven probably has an SSR already. Use it again only if its label matches the ratings below and it is not damaged.
- **Cooling fan:** runs on line voltage. The original board switches it with a triac on the board, so a new controller needs the separate fan SSR.
- **Supply:** the original transformer gives 9V AC, which the board turns into about 12V DC for the system fan and then 5V. A new controller needs 5V for the ESP32 board and the display, and 12V for the system fan. The transformer in the 120 V version (110V to 9V AC, 5 W) gives only about 3.5 W after rectifying. That is too tight for the ESP32 with Wi-Fi, the backlight and the fan together. Use it only for the zero-crossing detector, and add a separate supply; see the ratings below.

**Keypad connector:** 1 = GND, 2 = F1, 3 = F2, 4 = F3, 5 = F4, 6 = S. The original pull-up resistors are on the old board, so add those in the table above.

**Display connector (20 pins, 5V supply):**

| Pin | Signal | Connect to |
|---|---|---|
| 1 / 2 | VSS / VDD | GND / 5V |
| 3 | V0 (contrast) | Middle of two 4.7k resistors in series: one goes to pin 18, the other through a 10k adjustable resistor to 5V |
| 4 / 5 / 6 | RS / R/W / E | GPIO 14 / GND / GPIO 2 |
| 7–14 | DB0–DB7 | GPIO 25, 26, 27, 32, 33, 19, 21, 12 |
| 15 / 16 | CS1 / CS2 | GPIO 15 / GPIO 13 |
| 17 | /RST | 10k to 5V and a capacitor, for example 100 nF, to GND. Not to the ESP32 |
| 18 | VEE | Negative voltage from the display, only for the contrast resistors |
| 19 / 20 | Backlight + / − | 5V / GND through 10 Ω, 1 W. The original board limits the current with a transistor; use a smaller resistor only if the backlight is too dark and the measured current is acceptable |

Without the contrast circuit or the reset resistor, the display can stay blank although the firmware works.

**Thermocouple colours:** the schematic gives red as plus and blue as minus. In the US colour code for type K, red is **minus**. Do not rely on the colours; the reading must rise when the sensor is warmed.

**Zero-crossing detector from the 9V AC winding.** This avoids a direct connection to line voltage. It is a proposal that has not been built yet:

1. Connect the 9V AC winding through a 1k, ½ W resistor to the two AC pins of a small bridge rectifier, for example a DF04M. Do not add a capacitor after the bridge, because it would remove the zero crossings.
2. Connect the bridge's plus to pin 1 and its minus to pin 2 of an **H11L1** optocoupler. The H11L1 has only one LED inside, so without the bridge it would give half the pulses.
3. Connect pin 6 to 3.3V and pin 5 to GND, with 100 nF between them, close to the part.
4. Connect pin 4 to GPIO 4, with 10k from pin 4 to 3.3V. Leave pin 3 open.

GPIO 4 then gets one short pulse at each zero crossing, 120 per second at 60 Hz, as the firmware expects. The transformer must be connected before the E-STOP contactor. A small transformer with almost no load gives more than 9V, up to about 14V; the circuit allows for this.

**SSR that does not switch reliably with 3.3V:** connect its plus input to 5V and its minus input to the collector of an NPN transistor such as a 2N3904, emitter to GND, base through 1k to GPIO 16 (or 17). Keep the 10k resistor from the GPIO to GND. The firmware does not need a change.

### Ratings for the 120 V model

These values are for a measured heater resistance of **8.7 Ω**, which is 13.8 A and about 1650 W at 120 V. Sellers give 1500 W for the T962A. The values are a guide for choosing parts. Whoever does the mains wiring must confirm them against the type plate, the data sheets and the local electrical code.

**For another oven, first check the real current.** Unplug the oven, disconnect the heater wires and measure the heater's total resistance, as it is connected in the oven. Current = 120 ÷ resistance.

| Measured | Current at 120 V | Meaning |
|---|---|---|
| About 8.5 to 10 Ω | 12 to 14 A | 1450 to 1700 W; the table below applies |
| Clearly less, for example 4.4 Ω | 27 A | The table below is **too small**. Have the parts and the circuit sized for the measured current |
| Clearly more, for example 38 Ω | 3 A | Probably heaters for 240 V, which give only a quarter of their power at 120 V |

| Part | Rating for 13.8 A at 120 V |
|---|---|
| Supply circuit | Dedicated 120 V, 20 A circuit with GFCI protection. 15 A is too small: 13.8 A for a long time needs a circuit of at least 17.3 A. Do not use the circuit for other large loads at the same time |
| Heater wiring | 12 AWG copper or larger. Near the heaters, use wire with high-temperature insulation |
| Fuse in the oven | 20 A, at least 125 V AC |
| Second fuse for the small loads | 3.15 A time-delay, at least 125 V AC, in the line wire to the transformer, 12 V supply, contactor coil and fan SSR. The 20 A fuse does not protect their thinner wires. Check the value when the fan's label can be read |
| Heater SSR | Zero-crossing type for AC loads, 40 A, load voltage including 120 V (often marked 24–280 V AC), input including 3 V DC (often marked 3–32 V DC). Mount it on a heat sink made for at least 20 A, because the SSR typically gives off 15 to 21 W |
| Cooling fan SSR | Zero-crossing type for AC loads, same voltages. At least 3 times the current on the fan's label, and suitable for motors. Its minimum load current must be below the fan's current. If the label cannot be read yet: 5 to 10 A with a minimum load current of 50 mA or less suits a typical small AC fan, but check it against the label before connecting the fan |
| Contactor | Two poles, for line and neutral of the heater. At least 25 A for resistive loads (AC-1), 120 V AC / 60 Hz coil |
| E-STOP, power contact | 120 V AC, for the current of the contactor coil |
| E-STOP, signal contact | Suitable for low-level signals, because it switches only 3.3 V and 0.3 mA |
| Thermal cutoff in the coil circuit | 120 V AC, for the current of the contactor coil. The trip temperature is not decided yet (`Todo.md`, D7) |
| Zero-crossing detector | Connected to the 9V AC winding as described above, or a module for 120 V AC, 60 Hz with an isolated output of at most 3.3 V |
| Controller supply | Enclosed, isolated and safety-approved (UL or equivalent) supply, 120 V AC to 12 V DC, at least 1.5 A. Plus an adjustable step-down converter, at least 2 A, for the ESP32 board and the display. Set it to 5.25 V; see below |
| Mains inlet, cable and switch | 120 V, at least 15 A |
| Test lamp at line voltage | 120 V, 40 to 100 W, incandescent or halogen |
| Transformer for the 24 V test | 120 V input, 24 V AC output, rated for more than the 24 V lamp's power |

Inexpensive SSRs often carry less than the printed current. Buy from a known manufacturer or distributor.

### Checking the thermocouple modules

AD8495 boards differ in their output offset, and sellers often do not state it. Measure it before the first run, with the heater disconnected:

1. Connect the thermocouple, power the board from 3.3V and wait until everything is at room temperature.
2. Measure the voltage between the board's OUT and GND.
3. Calculate the offset: voltage − 0.005 × room temperature in °C. For example, 1.36 V at 22°C gives 1.25 V, and 0.11 V gives 0 V.
4. If it is not about 1.25 V, set `TC_AMP_OFFSET_V` in `main/Config.h` to the measured value and build again. Both boards must have the same offset. A wrong value of 0.05 V shifts all temperatures by 10°C.
5. Check both sensors in boiling water or against a separate thermometer.

## Main Menu

On boot, the main menu displays:
1. **Run Reflow** — select and start a recipe
2. **Create Recipe** — create a new recipe
3. **Edit Recipe** — change, rename or delete an existing recipe
4. **Bake Mode** — simple constant-temperature bake/drying
5. **Settings** — temperature unit and longest bake time
6. **Calibration** — thermocouple offsets, calibration test, and a view of its results

Use **F1 (UP)** and **F2 (DOWN)** to scroll. Press **S (SELECT)** to enter the highlighted item.

## Creating a Recipe

Select **Create Recipe** to create a new recipe with default values, then edit fields:

| Parameter | Range | Default | Description |
|-----------|-------|---------|-------------|
| Preheat Temp | 25–270°C | 150°C | Temperature at the end of the ramp. Limited to Soak Temp |
| Soak Temp | 25–270°C | 180°C | Temperature at the end of the soak |
| Peak Temp | 25–270°C | 220°C | Maximum reflow temperature |
| Ramp Time | 0–600 sec | 90 sec | Time to reach preheat temperature |
| Soak Time | 0–300 sec | 60 sec | Time for the slow rise from preheat to soak temperature. If it is 0, the ramp goes straight to soak temperature |
| Reflow Time | 0–300 sec | 45 sec | Time to rise from soak to peak temperature |
| Hold Time | 0–120 sec | 10 sec | Additional hold at peak |
| Fine-Tune | ON/OFF | OFF | Per-profile adaptive gain fine-tuning |

The highest setpoint is 270°C, which leaves a margin below the 290°C over-temperature stop. Recipes saved earlier with higher values are reduced to 270°C when the controller starts.

**Editing controls:**
- **F4 (RIGHT)**: Move to the next field (returns to the first after the last)
- **F1 (UP) / F2 (DOWN)**: Increase / decrease value (temperatures in 5°C steps, times in 5s steps; **toggles Fine-Tune ON/OFF**)
- **S (SELECT)**: Save recipe and return to main menu
- **F3 (LEFT)** on any field: Cancel and return to main menu

**About Fine-Tuning**: When enabled (ON), the controller judges each heating stage by its overshoot, mean error and oscillation, counted from when the temperature first reaches the setpoint. It adjusts the heater gains by 5–10% per run. The new gains are saved to the recipe only if the run completes. A bake is not tuned. Saving a new calibration replaces all fine-tuned gains.

## Changing, Renaming or Deleting a Recipe

Select **Edit Recipe**, choose a recipe and press **S (SELECT)**. Then choose:

- **Edit values**: the same fields as for a new recipe.
- **Rename**: **F1 (UP) / F2 (DOWN)** change the underlined letter, and **F4 (RIGHT)** moves to the next one. After the first empty position it returns to the start. Use spaces to remove letters at the end. **S** saves, **F3 (LEFT)** cancels. Names have up to 23 characters, and each name can be used only once.
- **Delete**: press **S** to delete the recipe, or **F3 (LEFT)** to keep it. A deleted recipe cannot be restored.

New recipes are named New1, New2 and so on.

## Running a Reflow Cycle

1. From main menu, select **Run Reflow**
2. Choose a recipe from the recipe list using **F1 (UP) / F2 (DOWN)**
3. Press **S (SELECT)** to confirm and start
4. The running display shows:
   - Stage name (PREHEAT → SOAK → REFLOW → HOLD → COOLDOWN) with elapsed time
   - Setpoint and actual temperatures
   - Heater power bar with percentage
   - Fan/cooling power bar with percentage
   - TC1 and TC2 individual temperatures
   - Mini temperature bar at the bottom (actual vs setpoint)
5. During a run, press **F3 (LEFT) / F4 (RIGHT)** to toggle between the running display and a full-screen live temperature graph
6. If the oven falls more than 20°C behind the setpoint, the profile clock pauses and the display shows WAIT. The clock also waits until the oven is within 3°C of the peak before the hold starts. If the pauses add up to more than 5 minutes (20 minutes for a bake), the run stops with "Temperature not reached"
7. During cooldown the heater is off and the fan follows the falling setpoint. Cooldown lasts at least 60 seconds and continues until the oven is below 100°C, for at most 5 more minutes
8. The buzzer sounds and the display returns to the menu

The fan also runs if the oven gets more than 5°C too hot, except during preheat. Heater and fan never run together.

**To end a run early**, press **S (SELECT)** twice within about 3 seconds. The heater switches off, and the oven cools down as after a normal run. Fine-tuning results of a stopped run are not saved. In an emergency, use the E-STOP and disconnect mains power.

## Bake Mode

For drying solder paste, preheating PCBs, or general baking:
- Temperature range: 25–270°C
- Duration: 1 minute up to system max (default 300 min), counted from when the oven is within 20°C of the target
- Constant temperature hold with PID control
- **F1 (UP) / F2 (DOWN)**: Adjust value
- **F4 (RIGHT)**: Switch between temperature and duration fields
- **S (SELECT)**: Start bake cycle
- **F3 (LEFT)**: Return to main menu

## Settings

| Setting | Range | Description |
|---------|-------|-------------|
| Units | °C / °F | Change with **F1 (UP)**, **F2 (DOWN)** or **S (SELECT)** |
| Max Bake | 5–999 min | Maximum allowed bake duration, in steps of 5 minutes. Change with **F1 (UP) / F2 (DOWN)** |

Press **F4 (RIGHT)** to move to the other setting, and **F3 (LEFT)** to save and return to main menu.

## Calibration Submenu

Select **Calibration** from the main menu to open the calibration submenu with three options:

1. **TC Offsets** — correct the reading of each thermocouple; see **Calibration** under Maintenance.
2. **Profile Cal Test** — heats at full power, then cools at full fan speed, and measures the heating and cooling rates in five temperature bands (up to 100, 150, 200, 250°C and above) and the dead times. Each profile stage uses the rate at its own temperature. Press **S** on the results screen to apply them to all recipes with a 1.2× safety margin; **F3**, a stop or an E-STOP keeps the previous calibration.
3. **View Cal Info** — read-only viewer for all stored calibration data and PID gains.

### View Cal Info Screen

The **View Cal Info** screen has three pages cycled by pressing **S (SELECT)**:

- **PID Gains page** (default): shows recipe name, recipe index, and heater PID gains (Kp/Ki/Kd) and cooling gain (Kp) per zone, in percent of full power. Use **F1 (UP) / F2 (DOWN)** to scroll through all recipes.
- **Cal Data page**: shows the heating and cooling rate measurements per zone from the last profile calibration test, and the measured heat and cool dead times (in seconds).
- **Recipe Temps page**: shows the recipe's temperature setpoints (preheat, soak, peak) and times (ramp, soak, reflow, hold), all in the user's selected temperature unit.

**Temperature unit conversion**: All temperature values throughout the UI (running display, plot, recipe edit, bake setup, calibration info) automatically convert to the unit selected in **Settings** (Settings → Units → °C or °F). Internal calculations always use °C; the display shows the converted value with a `C` or `F` suffix.

Press **F3 (LEFT)** at any time to return to the calibration submenu.

## Safety Features

### Automatic Shutdown Triggers
The system is designed to enter the E-STOP state and disable both SSR outputs in the cases below. Temperatures are checked about five times a second. Sensor faults and a missing mains signal stop a run or calibration test; in the menus they only prevent starting one. See **Known Issues** for the current limits.
- **Over-temperature** (checked at all times, also in the menus): Either sensor exceeds 290°C
- **Sensor fault**: Either sensor reads below 5°C (indicates TC disconnect)
- **Spatial delta**: Temperature difference between TC1 and TC2 exceeds 45°C
- **Heater stuck on** (checked at all times, also in the menus): The temperature rises by 20°C within a minute although the heater has been off for at least a minute. The controller cannot switch off a failed SSR. **Disconnect mains power.**
- **Temperature not rising**: The heater runs at full power for a minute, but a sensor rises by less than 5°C. Above 200°C, only a drop of more than 10°C counts. This indicates a detached sensor or a heater that does not work
- **Temperature not reached**: The oven was too slow for the profile, even after waiting. Check the door and the heater, or lower the temperature
- **No mains signal**: No zero-crossing pulses for half a second during a run. Without them the outputs cannot be switched correctly
- **Controller restarted**: The firmware crashed or stopped responding for 5 seconds, and the watchdog restarted it. The run is not resumed
- **E-STOP** (at all times, also in the menus): Button pressed, or its wire broken. The outputs are blocked immediately, without waiting for the other checks. Heater and fan stay off

### E-STOP Recovery
1. Resolve the fault condition (over-temp, sensor fault, etc.) and release the E-STOP button. While it is pressed, the display shows "Release E-STOP, or check its wiring." and the stop cannot be acknowledged
2. The display shows "EMERGENCY STOP", the reason, both sensor temperatures, and "Press SELECT to acknowledge"
3. Press **S (SELECT)** to acknowledge, silence the buzzer, and return to main menu
4. After an over-temperature stop, the display shows "Too hot. Wait for oven to cool." You can acknowledge once both sensors read below 280°C. If the sensors fail while the oven is too hot, restore them first
5. After "HEATER STUCK ON", disconnect mains power. You can acknowledge once the temperature has started to fall
6. If a problem remains, starting a run shows the reason, for example "Cannot start: sensors" or "Cannot start: no mains"

## Display Screens

### Calibration Test Running Display
```
=HEAT Z3/5 100%PWR 185C=
R:+1.2C/s M:+1.8C/s
HEAT  01:23     [S]Stop
┌────────────────────────┐
│        ∙∙ ∙∙           │
│     ∙∙∙  ∙  ∙∙         │
│   ∙∙          ∙∙       │
│  ∙              ∙      │
│ ∙                ∙     │
└────────────────────────┘
0C                   280C
```
The calibration test screen shows a real-time temperature-vs-time graph alongside the current phase (HEAT/COOL), zone, power level, current temperature (in user-selected °C or °F), current rate, max rate, and elapsed time. The graph Y-axis spans 0 to 280°C (or 536°F in Fahrenheit mode). Temperature and rate values respect the unit setting from **Settings** → **Units**.

### Startup Splash
```
Reflow Oven
 Controller
──────────────
Ver 1.11.0
50 Hz
```
Shown briefly on boot. Displays firmware version and auto-detected line frequency. If measurement fails, shows "Measuring..." until timeout.

### Live Run Display (default view)
```
PREHEAT  02:30
Set:150C Act:142C
PWR [████░░░░░] 45%
FAN [██░░░░░░░] 20%
TC1:142C TC2:140C
[▄▄▄▄▄▄▄▄▄▄▄▄▄▄|  ]
S:Stop
```
Shows stage + elapsed time, setpoint vs actual, heater power bar with %, cooling fan bar with %, individual TC readings, a mini temperature bar (filled = actual, vertical line = setpoint), and a hint for the **S** key at the bottom. All temperature values respect the unit selected in **Settings** and display with a `C` or `F` suffix.

### Live Plot View
```
Plot SP:150C (or 302F in Fahrenheit mode)
┌────────────────────────────┐
│     ∙ ∙∙ ∙∙ ∙             │
│    ∙∙ ∙ ∙ ∙ ∙∙ ∙∙ ∙∙     │
│   ∙∙ ∙   ∙   ∙   ∙  ∙∙   │
│  ∙∙           ∙     ∙ ∙   │
│ ∙∙                  ∙∙    │
│ ∙                    ∙∙   │
│∙                      ∙   │
└────────────────────────────┘
```
Full-screen temperature graph showing actual vs setpoint over time. Toggle with **F3 (LEFT) / F4 (RIGHT)** during a run. The setpoint line appears as a dashed row of pixels. The graph always shows the most recent 116 samples.

### Calibration Info View (PID Gains page)
```
= Cal PID Info =  S:Nxt
1/3 LeadFree
Z0 4.0/0.03/40 C:5.0
Z1 4.0/0.03/40 C:5.0
Z2 4.0/0.03/40 C:5.0
Z3 4.0/0.03/40 C:5.0
Z4 4.0/0.03/40 C:5.0
^v:Rec <:Back
```
Recipes are scrolled with **F1 (UP) / F2 (DOWN)**. Press **S** to cycle to next page.

### Calibration Info View (Cal Data page)
```
= Cal Data (C/s) = S:Nxt
Heat 1.2 1.5 1.8 2.1 2.4
Cool 0.8 1.1 1.3 1.5 1.7
Delay H:1.2s C:5.7s
<:Back
```
Shows heating/cooling rates per zone (in °C/s) and dead times (in seconds) from the last profile calibration test.

### Calibration Info View (Recipe Temps page)
```
= Recipe Temps =   S:Nxt
1/3 LeadFree
Pre:150C Soak:180C
Peak:220C
Ramp:90s Soak:60s
Reflow:45s Hold:10s
^v:Rec <:Back
```
Shows recipe temperature setpoints (in user-selected °C or °F) and timing parameters. Press **S** to cycle to PID Gains page.

### Plot Axes
- X-axis: the most recent 116 samples, about 4–5 minutes
- Y-axis: 0–280°C
- Setpoint line: dashed row of pixels
- Actual temperature: connected line segments

## Maintenance

### Calibration
Thermocouple offsets (TC1 and TC2) are stored in NVS and applied automatically at startup. To calibrate:
1. Place a calibrated temperature probe next to the oven TC
2. Open **Calibration → TC Offsets**. The screen shows the offset and the current reading of both sensors
3. Wait until the temperature is stable. Press **F1 (UP) / F2 (DOWN)** until the reading matches the probe (0.5°C steps, up to ±20°C). Changes apply at once. **S** sets the offset to 0
4. Press **F4 (RIGHT)** for the other sensor, and **F3 (LEFT)** to save and go back

Offsets also shift the over-temperature check, so a wrong offset makes it less accurate. For large errors, check the module offset first; see **Checking the thermocouple modules**.

### Sensor Check
If a run stops with "Sensor fault" or "Temperature not rising":
- Verify K-type thermocouple connections to the ADS1015
- Check for open circuits or damaged TC wires
- Ensure ADS1015 power (3.3V) is stable

## Troubleshooting

| Symptom | Likely Cause | Solution |
|---------|-------------|----------|
| No display | LCD wiring issue | Check D0–D7, RS, E, CS1, CS2 connections |
| Blank after power-up, or the ESP32 keeps restarting | F3 held while switching on, or LCD D7 pulled high | Release F3 and restart; check D7 as described under Wiring |
| Temp reads 0°C | TC disconnected | Check thermocouple wiring |
| Run stops at once with a fault | TC2 missing, or converter not responding | Check both thermocouples and the ADS1015 wiring and power |
| Temp reads erratic | Noise on I2C lines | Shorter wires, add pull-ups |
| Oven not heating | SSR wiring or ZC signal | Check SSR gate and zero-cross wiring |
| Cycle stops early | A safety check stopped it | The stop screen shows the reason; see **Safety Features** |
| "Cannot start: no mains" | No zero-crossing pulses | Check the mains supply and the detector wiring to GPIO 4 |
| "Controller restarted" | The firmware crashed or stopped responding | Connect the serial monitor to see the cause before using the oven again |
| "E-STOP pressed" although it is not | Broken wire, loose plug, or a button with a normally open contact | Check that GPIO 35 is connected to GND while the button is released |
| Buzzer constant | The E-STOP alarm sounds until the stop is acknowledged | Follow **E-STOP Recovery** |
| "Recipe list full!" | 10 recipes are already stored | Delete or edit an existing recipe |
| "No recipes yet" | No recipe is stored | Select **Create Recipe** |
| "Name already used" | Another recipe has this name | Choose another name |
| "Saving failed!" | The settings memory is full or faulty | Try again. If it keeps failing, run `idf.py erase-flash` and flash again; this erases all recipes and settings |
| "Settings not loaded!" | The settings memory could not be opened | Restart. If it keeps appearing, erase and flash again as above |
| "Damaged recipe removed" | A stored recipe failed its check at startup | Enter that recipe again. The message returns at each start until something is saved |
| Recipes or settings missing after a firmware update | Partition layout changed after v1.11.0 | Enter them again |
| Wrong line frequency | Mains missing at startup | Check ZC input signal; the fallback is 50Hz, also if the measured value is not between 45 and 65Hz |

## Technical Specifications

- **Control period**: ~2.13s (60Hz) / ~2.56s (50Hz) — auto-detected at startup
- **UI refresh**: ~30ms
- **Power resolution**: 256 steps, spread evenly in full mains cycles
- **Temperature resolution**: 0.4°C (12-bit ADC, AD8495 at 5 mV/°C)
- **ADC range**: ±4.096V (ADS1015)
- **Line frequency**: Auto-detected 50Hz or 60Hz via ZC interrupt timing
- **Recipe storage**: 10 recipes in NVS
- **Control gains**: separate sets per recipe for preheat, soak, reflow with hold, and cooldown
- **Feedforward**: heater power calculated from the ramp and the calibrated heating rate, up to 80%. Only after a calibration
- **Fine-tuning**: 5–10% per run and stage, for heater gains only
- **Temperature filtering**: about 1.5 s on both thermocouples. The over-temperature check uses unfiltered values

## Firmware Version

The version and the mains frequency are shown on the startup screen and in the serial monitor. This manual describes the development version after v1.11.0, which still reports itself as 1.11.0.
