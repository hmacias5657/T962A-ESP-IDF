#pragma once

#include <stdint.h>
#include <stddef.h>

#define FIRMWARE_VERSION_MAJOR 1
#define FIRMWARE_VERSION_MINOR 11
#define FIRMWARE_VERSION_PATCH 0

// T962A pin mappings for ESP32-WROOM-32 boards, which have no GPIO 37 or 38. See "Wiring" in
// user_manual.md for the external resistors.
#define PIN_ZC_INTERRUPT GPIO_NUM_4
#define PIN_SSR_GATE GPIO_NUM_16
#define PIN_COOLING_FAN_SSR GPIO_NUM_17
#define PIN_BUZZER GPIO_NUM_18
#define PIN_BTN_F1_UP GPIO_NUM_36 // input-only, no internal pull-up
#define PIN_BTN_F2_DOWN GPIO_NUM_5
#define PIN_BTN_F3_LEFT GPIO_NUM_0   // also the BOOT button: low at power-up = programming mode
#define PIN_BTN_F4_RIGHT GPIO_NUM_39 // input-only, no internal pull-up
#define PIN_BTN_S_SELECT GPIO_NUM_34 // input-only, no internal pull-up
#define PIN_ESTOP GPIO_NUM_35        // input-only, no internal pull-up
#define PIN_I2C_SDA GPIO_NUM_22
#define PIN_I2C_SCL GPIO_NUM_23

// KS0108 128x64 GLCD (8-bit parallel 6800 mode)
#define PIN_LCD_D0 GPIO_NUM_25
#define PIN_LCD_D1 GPIO_NUM_26
#define PIN_LCD_D2 GPIO_NUM_27
#define PIN_LCD_D3 GPIO_NUM_32
#define PIN_LCD_D4 GPIO_NUM_33
#define PIN_LCD_D5 GPIO_NUM_19
#define PIN_LCD_D6 GPIO_NUM_21
#define PIN_LCD_D7 GPIO_NUM_12  // must be low at power-up, or the ESP32 may not start
#define PIN_LCD_RS GPIO_NUM_14  // Register Select (A0)
#define PIN_LCD_E GPIO_NUM_2    // Enable strobe
#define PIN_LCD_CS1 GPIO_NUM_15 // Chip select – left half
#define PIN_LCD_CS2 GPIO_NUM_13 // Chip select – right half

// ADS1015
#define ADS1015_ADDR 0x48
#define ADS1015_FSR_VOLTS 4.096f

// Thermocouple amplifier (AD8495): output = TC_AMP_OFFSET_V + 5 mV per °C.
// The offset depends on the breakout board: 1.25 V on boards with a reference (e.g. Adafruit),
// 0 V if the REF pin is grounded.
#define TC_AMP_SENSITIVITY 0.005f
#define TC_AMP_OFFSET_V 1.25f

// Bresenham PID
#define BRESENHAM_CYCLES 256
#define ZC_HALF_CYCLE_US_DEFAULT 10000
#define PID_INTERVAL_MS_DEFAULT 2125
#define ZC_MEASURE_SAMPLES 20
// Accepted half-cycle range: 45 to 65 Hz
#define ZC_HALF_CYCLE_US_MIN 7692
#define ZC_HALF_CYCLE_US_MAX 11111
#define PID_ZONES 5
#define SAMPLES_PER_PID_INTERVAL 10 // temperature is read and checked about every 0.2 s

// Safety limits
#define OVERTEMP_C 290.0f         // either sensor, unfiltered
#define OVERTEMP_RELEASE_C 280.0f // an over-temperature stop can be acknowledged below this

// The values below are estimates. Check them on the oven (Todo.md, H2 and H4).
#define MAINS_LOST_MS 500 // no zero-crossing pulse for this long
// Heater off, but the temperature rises by STUCK_RISE_C within the window. Stored heat still
// raises it just after switching off, so the check starts later.
#define STUCK_SETTLE_MS 60000
#define STUCK_WINDOW_MS 60000
#define STUCK_RISE_C 20.0f
#define STUCK_RELEASE_DROP_C 5.0f
// Heater at full power, but a sensor does not follow
#define NO_HEATING_MIN_DUTY 0.9f
#define NO_HEATING_WINDOW_MS 60000
#define NO_HEATING_RISE_C 5.0f
#define NO_HEATING_HOT_C 200.0f
#define NO_HEATING_HOT_DROP_C 10.0f

// Resets the controller if a task hangs. The SSR pull-down resistors then keep the outputs off.
#define WATCHDOG_TIMEOUT_MS 5000

// Setpoint range. The margin below OVERTEMP_C leaves room for overshoot and for the difference
// between the two sensors, because control uses their average.
#define MIN_SETPOINT_C 25.0f
#define MAX_SETPOINT_C 270.0f
#define SENSOR_FAULT_C 5.0f
#define SPATIAL_DELTA_C 45.0f
#define MAX_BOARD_TEMP_C 85.0f

// Display
#define DISPLAY_WIDTH 128
#define DISPLAY_HEIGHT 64
#define PLOT_Y_MAX 280
#define PLOT_DURATION_SECS 480

// Active cooling starts this far above the setpoint. The gap keeps heater and fan from alternating.
#define COOLING_DEADBAND_C 5.0f
// After the profile ends, cooldown continues until the oven is below this temperature
#define COOLDOWN_END_C 100.0f
#define COOLDOWN_EXTRA_MAX_SEC 300

// The profile clock pauses while the oven is this far below the setpoint. The heater is then
// already close to full power.
#define PROFILE_MAX_LAG_C 20.0f
// The peak must be reached this closely before the hold (or cooldown) starts
#define PEAK_REACHED_C 3.0f
// Total pause after which a run is stopped
#define REFLOW_MAX_WAIT_SEC 300
#define BAKE_MAX_WAIT_SEC 1200

// NVS
#define NVS_NAMESPACE "reflow"
#define MAX_RECIPES 10
#define MAX_RECIPE_NAME_LEN 24

// Limits for recipe times and settings, used by the menus and when loading saved values
#define MAX_RAMP_SEC 600
#define MAX_SOAK_SEC 300
#define MAX_REFLOW_SEC 300
#define MAX_HOLD_SEC 120
#define DEFAULT_SOAK_SEC 60
#define MIN_BAKE_LIMIT_MIN 5
#define MAX_BAKE_LIMIT_MIN 999
#define MAX_TC_OFFSET_C 20.0f
#define TC_OFFSET_STEP_C 0.5f

#define NVS_CALIB_NAMESPACE "calib"

// Calibration test
#define CALIB_TEST_TIMEOUT_SECS 300
#define CALIB_SAFETY_MARGIN 1.2f
#define CALIB_ZONE_0_MAX 100.0f
#define CALIB_ZONE_1_MAX 150.0f
#define CALIB_ZONE_2_MAX 200.0f
#define CALIB_ZONE_3_MAX 250.0f
#define CALIB_COOLDOWN_TEMP 120.0f
#define CALIB_DT_THRESHOLD 0.5f
#define CALIB_COOL_TIMEOUT_SECS 300
#define CALIB_DEFAULT_DEAD_TIME_SECS 10.0f // if none was measured

// Default gains in percent of full power: kp per °C, ki per °C and second, kd per °C/s.
// Chosen on simulated ovens (test/test_simulation); check them on the real one.
#define DEFAULT_KP 4.0f
#define DEFAULT_KI 0.03f
#define DEFAULT_KD 40.0f
#define DEFAULT_COOLING_KP 5.0f

// Fine-tuning
#define FINE_TUNE_OVERSHOOT_C 3.0f
#define FINE_TUNE_STEADY_ERROR_C 2.0f
#define FINE_TUNE_OSCILLATION_C 3.0f
#define FINE_TUNE_ADJUST_RATE 0.05f
#define FINE_TUNE_DAMP_RATE 0.10f
#define FINE_TUNE_SETTLE_BAND_C 2.0f
#define FINE_TUNE_CROSSING_C 0.5f
#define FINE_TUNE_KP_MIN 0.1f
#define FINE_TUNE_KP_MAX 20.0f
#define FINE_TUNE_KI_MIN 0.0f
#define FINE_TUNE_KI_MAX 5.0f
#define FINE_TUNE_KD_MIN 0.0f
#define FINE_TUNE_KD_MAX 200.0f

// Feedforward
#define FF_CAP_PCT 0.80f
#define MAX_SETPOINT_RATE 6.0f // °C/s; faster changes are steps, not ramps
