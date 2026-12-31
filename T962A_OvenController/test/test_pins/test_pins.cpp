#include "unity.h"
#include "driver/gpio.h"
#include "Config.h"

static const int OUTPUTS[] = {PIN_SSR_GATE, PIN_COOLING_FAN_SSR, PIN_BUZZER,  PIN_I2C_SDA, PIN_I2C_SCL,
                              PIN_LCD_D0,   PIN_LCD_D1,          PIN_LCD_D2,  PIN_LCD_D3,  PIN_LCD_D4,
                              PIN_LCD_D5,   PIN_LCD_D6,          PIN_LCD_D7,  PIN_LCD_RS,  PIN_LCD_E,
                              PIN_LCD_CS1,  PIN_LCD_CS2};
static const int INPUTS[] = {PIN_ZC_INTERRUPT, PIN_BTN_F1_UP,    PIN_BTN_F2_DOWN, PIN_BTN_F3_LEFT,
                             PIN_BTN_F4_RIGHT, PIN_BTN_S_SELECT, PIN_ESTOP};

// Usable GPIOs on ESP32-WROOM-32 boards. Excludes 1 and 3 (USB serial) and 6-11 (flash).
static bool availableOnWroom(int pin) {
    static const int PINS[] = {0,  2,  4,  5,  12, 13, 14, 15, 16, 17, 18, 19, 21,
                               22, 23, 25, 26, 27, 32, 33, 34, 35, 36, 39};
    for (int p : PINS) {
        if (p == pin)
            return true;
    }
    return false;
}

void setUp(void) {}
void tearDown(void) {}

void test_pins_exist_and_are_used_once(void) {
    int used[40] = {};
    for (int p : OUTPUTS) {
        TEST_ASSERT_TRUE_MESSAGE(availableOnWroom(p), "pin not available on ESP32-WROOM-32");
        used[p]++;
    }
    for (int p : INPUTS) {
        TEST_ASSERT_TRUE_MESSAGE(availableOnWroom(p), "pin not available on ESP32-WROOM-32");
        used[p]++;
    }
    for (int n : used)
        TEST_ASSERT_TRUE_MESSAGE(n <= 1, "pin assigned twice");
}

void test_outputs_are_not_on_input_only_pins(void) {
    for (int p : OUTPUTS)
        TEST_ASSERT_TRUE(p < 34);
}

// GPIO 12 selects the flash voltage at power-up. A key's pull-up there would stop the ESP32.
void test_no_input_on_gpio12(void) {
    for (int p : INPUTS)
        TEST_ASSERT_TRUE(p != 12);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_pins_exist_and_are_used_once);
    RUN_TEST(test_outputs_are_not_on_input_only_pins);
    RUN_TEST(test_no_input_on_gpio12);
    return UNITY_END();
}
