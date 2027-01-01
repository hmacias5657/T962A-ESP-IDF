# First Power-Up Checklist

For the first tests of the controller on real hardware. Work from top to bottom, and do not go on while a step gives another result than expected. The pins are listed under **Wiring** in the [user manual](user_manual.md).

> **The oven's heater and fan stay disconnected for the whole checklist.** Parts 1 to 7 use only USB power, the enclosed 12 V supply and a low-voltage transformer. Only part 8 uses line voltage (120 V AC for this oven), with a lamp instead of the heater. Mains wiring must be done by someone qualified for it.

**You need:** a multimeter, a room thermometer, a cup of warm water (about 40°C) and one of hot water (about 50°C), jumper wires, a transformer with a 24 V AC output, a 24 V lamp, and for part 8 a 120 V lamp. For the last test in part 6, also a computer with ESP-IDF.

**Write down:**

| Value | Measured |
|---|---|
| Room temperature | ______ °C |
| TC1 amplifier: OUT voltage / offset | ______ V / ______ V |
| TC2 amplifier: OUT voltage / offset | ______ V / ______ V |
| Mains frequency shown | ______ Hz |
| Heater resistance / current (120 ÷ resistance) | 8.7 Ω / 13.8 A |
| Date, firmware commit | ______ |

## 1. Before connecting power

With everything unpowered, measure with the multimeter:

- [ ] 3.3V to GND: no short circuit
- [ ] GPIO 16 to GND and GPIO 17 to GND: about 10 kΩ each. These resistors keep heater and fan off while the ESP32 starts
- [ ] GPIO 34, 35, 36 and 39 to 3.3V: about 10 kΩ each, with no key pressed and **the E-STOP connector unplugged**
- [ ] E-STOP plugged in again, GPIO 35 to GND: about 0 Ω. Press the button: about 10 kΩ or more
- [ ] Display R/W pin to GND: 0 Ω
- [ ] Diode on the ESP32 board: plug a USB cable into the board only, not into the computer. Set the multimeter to diode test, with red on the board's 5V pin and black on the 5V contact of the cable's free end: no connection (OL). With the probes swapped: about 0.2 to 0.5 V. If it conducts both ways, the board has no diode: never connect USB and the 12 V supply at the same time
- [ ] ADS1015 ADDR pin to GND: 0 Ω
- [ ] Heater and fan SSR outputs: nothing connected
- [ ] Oven unplugged: earth pin of the mains inlet to **bare metal of every case panel and the door**: less than 1 Ω. Paint often prevents this contact in the original oven. Without it, a fault can make the case live. Chassis measured once already: 0 Ω
- [ ] Oven unplugged and heater wires disconnected: heater wires to the metal case: no connection (the meter shows OL). Measured once already: OL. Total heater resistance about 8.7 Ω, as measured before. If it is clearly different, the ratings in the user manual do not apply

## 2. Display and amplifier modules, without the ESP32

- [ ] Step-down converter with nothing connected to its output: set it to **5.25 V**. Switch off before connecting the rest
- [ ] Power only the display. Measure its D7 pin to GND: **close to 0 V**. If it is pulled high, the ESP32 may not start; correct this first
- [ ] Power both AD8495 modules from **3.3V**, with the thermocouples connected and at room temperature. Measure each OUT to GND. Offset = voltage − 0.005 × room temperature. Example: 1.36 V at 22°C gives 1.25 V
- [ ] The two offsets are within about 0.01 V of each other (0.01 V is 2°C)
- [ ] The offset is 1.25 V. If not, change `TC_AMP_OFFSET_V` in `main/Config.h`, then build again

## 3. Start, display and keys (USB power only)

Leave the 12 V supply off. The display and the buzzer also work from USB. The contrast can differ slightly between USB and the 12 V supply.

- [ ] USB only: 5V pin of the ESP32 board to GND: about 4.5 to 5 V
- [ ] USB only: + contact of the heater SSR connector to GND: less than 1 V. If it is about 5 V, the 1N5822 is missing or the wrong way round
The zero-crossing signal is not connected yet.

- [ ] Run `idf.py set-target esp32`, then `idf.py -p PORT flash monitor`. Replace PORT with your serial port. Expected in the monitor: `OvenController v1.11.0 starting...`, after about 2 seconds `ZC freq measurement timed out`, then `Startup complete, 0 recipes`
- [ ] The display shows the start screen for about a second with "50 Hz" (the default without a signal), then `=== Menu ===`. Text is readable on both halves
- [ ] F1 and F2 move the cursor up and down, and repeat while held
- [ ] **Run Reflow**, then S: "No recipes yet"
- [ ] **Settings**: F4 moves to the other line, F3 goes back to the menu
- [ ] GPIO 16 and GPIO 17 to GND: 0 V. Switch the power off and on: they stay at 0 V

Then unplug USB and switch on the 12 V supply:

- [ ] 5V pin of the ESP32 board to GND: about 4.7 to 5.1 V, and its 3.3V pin 3.2 to 3.4 V. The display shows the menu

If the display stays blank, check that F3 was not held during power-up, then check the display wiring.

## 4. E-STOP button

- [ ] Press and hold the E-STOP in the menu: the alarm sounds at once, and the display shows "E-STOP pressed" and "Release E-STOP, or check its wiring."
- [ ] Press S while it is held: nothing changes
- [ ] Release it: "Press SELECT to acknowledge." The alarm continues. S returns to the menu and ends the alarm
- [ ] **Unplug the E-STOP connector:** the same stop appears. If it does not, the 10 kΩ resistor to 3.3V is missing. Do not continue without it
- [ ] Plug it in and acknowledge. Hold the E-STOP while switching on: the stop appears after the start screen

## 5. Temperature sensors

Open **Calibration → TC Offsets**, which shows both readings.

- [ ] Both readings are within 3°C of the room thermometer. A larger error usually means a wrong `TC_AMP_OFFSET_V`
- [ ] Warm **TC1** with your fingers: only TC1 rises. Do the same with TC2
- [ ] The reading **rises** when a sensor is warmed. If it falls, the two thermocouple wires are swapped
- [ ] Wait at least 2 minutes after power-up, then put both sensors in the hot water: "HEATER STUCK ON". This is correct, because the temperature rises quickly while the heater is off. The stop screen shows both temperatures; they match within 3°C
- [ ] Take them out. After they have cooled by 5°C, "Press SELECT to acknowledge." appears
- [ ] Unplug one thermocouple. Many modules then give their highest voltage: "Over-temperature". Others give a low one: "Sensor fault!" on the offset screen. **A believable temperature is not acceptable**, because a broken sensor would go unnoticed
- [ ] Wait a minute, plug it in again, wait for a normal reading and acknowledge if there was a stop. If you plug it in sooner, "HEATER STUCK ON" can appear, because the reading seems to have risen
- [ ] Unplug the ADS1015: "Sensor fault!" on the offset screen and `Temperature converter not responding` in the monitor. Switch off before plugging it in again

To check the over-temperature stop without heat: switch off, disconnect the amplifier from ADS1015 input A0, connect A0 to 3.3V and switch on.

- [ ] "Over-temperature", with TC1 at about 410°C (with a 1.25 V offset). Switch off and restore the wiring

## 6. Zero-crossing and outputs, with a low-voltage lamp

**Which lamp?** The lamp must be rated for the voltage that feeds it. Here that is 24 V from the transformer, so that a wiring mistake is not dangerous. A 24 V lamp must never be connected to line voltage, and a 120 V lamp hardly glows at 24 V.

If your zero-crossing detector or SSR does not work at 24 V, skip the steps here that need it, and do them in part 8.

**Setup:**

- Feed the zero-crossing detector from the 24 V transformer if it works at that voltage. For the H11L1 detector from the user manual, use a 3.3k, ½ W resistor instead of 1k during this test, and change it back before connecting the 9 V winding. Before connecting it to GPIO 4, check that its output never exceeds 3.3V.
- Switch on the 12 V supply. The SSR outputs get no power from USB. If the diode test in part 1 failed, unplug USB first.
- Connect the lamp to the same transformer through the **heater SSR**. Check in the SSR's data sheet that it can switch 24 V AC, and that its input works with 3V and less than about 12 mA. Otherwise it needs a transistor.
- The thermocouples stay at room temperature.

**Mains signal**

- [ ] Before the signal is connected, start a bake (**Bake Mode**, S): "Cannot start: no mains"
- [ ] Connect the signal and restart. The start screen and the monitor show your mains frequency, 50 or 60 Hz

**Heater output**

- [ ] The lamp is off in the menu and during start-up
- [ ] Start a bake at 100°C. Within 3 seconds the display shows PWR 100% and WAIT, and the lamp is fully on
- [ ] After about a minute: "Temperature not rising", lamp off. This is correct, because the lamp does not warm the sensors. Acknowledge
- [ ] Start a bake a few degrees **above** room temperature. The display shows PWR of about 4% for each degree of difference, for example 20% for 5°C, and the lamp flashes regularly
- [ ] Press S twice: the display returns to the bake screen and the lamp is off

**E-STOP and faults.** Start the 100°C bake again before each test:

- [ ] Press the E-STOP: the lamp goes off **at once**. It stays off after releasing the button, and after acknowledging
- [ ] Unplug the E-STOP connector: the same
- [ ] Disconnect the zero-crossing signal: "No mains signal" and lamp off within about a second
- [ ] Unplug one thermocouple: a stop and lamp off within about a second
- [ ] Press the RESET button of the ESP32 board: the lamp goes off, and no run is active after the restart

**Fan output.** Switch off, and move the lamp to the **fan SSR**:

- [ ] Start a bake at 25°C and put both sensors in the warm water (40°C). The display shows PWR 0% and FAN of about 50%, and the lamp flashes. 5% of power is added per degree, starting 5°C above the setpoint
- [ ] Take the sensors out and let them cool: FAN returns to 0%

**Watchdog.** This needs a temporary change. Connect the lamp to the heater SSR again, and in `main/main.cpp`, in `uiTask`, add this line directly above `esp_task_wdt_reset();`:

```cpp
while (gpio_get_level(PIN_BTN_F2_DOWN) == 0) {} // TEMPORARY TEST
```

- [ ] Build, flash, start a 100°C bake and hold F2. The lamp goes off after about 5 seconds and the controller restarts. Release F2. The display shows "Controller restarted", and the lamp stays off after acknowledging
- [ ] **Remove the line**, build and flash again. Holding F2 no longer causes a restart

## 7. E-STOP power cut-off

Only after all steps above, with the complete wiring, but **mains still disconnected**:

- [ ] The second E-STOP contact is in series with the coil of the contactor that feeds the heater SSR. Measured with the multimeter, the coil circuit opens when the button is pressed
- [ ] The independent thermal cutoff is in the same coil circuit, or directly in the heater supply, and suits the oven
- [ ] The zero-crossing detector is connected before the contactor, so that the mains signal remains during an E-STOP
- [ ] The metal case is connected to protective earth: repeat the measurement from part 1 with the final wiring
- [ ] The mains switch disconnects both line and neutral

## 8. Outputs at line voltage, with a lamp instead of the heater

This tests the real zero-crossing detector, SSRs and contactor. **Parts of the circuit now carry dangerous voltage.** Use a fused supply with a residual-current device (RCD or GFCI), cover all live connections, and disconnect the plug before every change to the wiring. Do not touch or measure the circuit while it is live.

**Setup:**

- Use a **120 V incandescent or halogen lamp** of about 40 to 100 W. A 240 V oven needs a 240 V lamp. LED lamps are unsuitable, because they can glow when the SSR is off and do not show partial power correctly.
- SSRs, contactor, its coil and the detector must have the ratings listed under **Ratings for the 120 V model** in the [user manual](user_manual.md).
- Connect the lamp in place of the heater, after the contactor and the heater SSR. The heater stays disconnected.
- Disconnect the USB cable, unless the computer runs on battery or the USB connection is isolated.

**Tests:**

- [ ] The start screen shows your mains frequency, 50 or 60 Hz
- [ ] The lamp is off during start-up and in the menu. A faint glow is leakage through the SSR; full brightness means a wiring fault or a failed SSR
- [ ] Repeat **Heater output** from part 6. The results are the same
- [ ] Repeat the E-STOP test: the lamp goes off at once, and the contactor opens audibly. The display keeps working. After releasing the button and acknowledging, the lamp stays off
- [ ] Repeat the test with one thermocouple unplugged. Disconnect the plug before unplugging or reconnecting it, and expect "Over-temperature" or "Cannot start: sensors"
- [ ] Disconnect the plug, move the lamp to the fan SSR and repeat **Fan output** from part 6

## Result

- [ ] Every step gave the expected result. Mark **H1**, **H2** and the first half of **H3** as done in `Todo.md`, and write down any differences

The heater may be connected only after this. The next step is H4: a supervised run at low temperature, with the thermal cutoff fitted and a separate thermometer in the oven.
