#include "unity.h"
#include "ButtonDebouncer.h"
#include "Config.h"
#include "esp_timer.h"

static const gpio_num_t KEYS[] = {PIN_BTN_F1_UP,    PIN_BTN_F2_DOWN,  PIN_BTN_F3_LEFT,
                                  PIN_BTN_F4_RIGHT, PIN_BTN_S_SELECT, PIN_ESTOP};

void setUp(void) {
    g_stubTimeUs = 1000000;
    for (gpio_num_t pin : KEYS)
        g_stubGpioLevel[pin] = 1;  // not pressed
}
void tearDown(void) {}

static int countPresses(ButtonDebouncer& b, gpio_num_t pin, int ms) {
    int presses = 0;
    for (int i = 0; i < ms; i += 10) {
        g_stubTimeUs += 10000;
        b.update();
        if (b.isPressed(pin)) {
            presses++;
            b.clearPress(pin);
        }
    }
    return presses;
}

void test_only_up_and_down_repeat_while_held(void) {
    for (gpio_num_t pin : KEYS) {
        const bool repeats = pin == PIN_BTN_F1_UP || pin == PIN_BTN_F2_DOWN;
        ButtonDebouncer b;
        countPresses(b, pin, 200);
        g_stubGpioLevel[pin] = 0;
        TEST_ASSERT_EQUAL_INT(1, countPresses(b, pin, 500));
        const int held = countPresses(b, pin, 1000);
        if (repeats)
            TEST_ASSERT_INT_WITHIN(2, 10, held);
        else
            TEST_ASSERT_EQUAL_INT(0, held);
        g_stubGpioLevel[pin] = 1;
        TEST_ASSERT_EQUAL_INT(0, countPresses(b, pin, 1000));
    }
}

void test_short_press_counts_once_and_bounce_not_at_all(void) {
    ButtonDebouncer b;
    countPresses(b, PIN_BTN_F1_UP, 200);
    for (int i = 0; i < 20; i++) {  // contact bounce
        g_stubGpioLevel[PIN_BTN_F1_UP] = i % 2;
        TEST_ASSERT_EQUAL_INT(0, countPresses(b, PIN_BTN_F1_UP, 20));
    }
    g_stubGpioLevel[PIN_BTN_F1_UP] = 0;
    int presses = countPresses(b, PIN_BTN_F1_UP, 200);
    g_stubGpioLevel[PIN_BTN_F1_UP] = 1;
    TEST_ASSERT_EQUAL_INT(1, presses + countPresses(b, PIN_BTN_F1_UP, 1000));
}

void test_key_held_at_power_up_is_ignored(void) {
    g_stubGpioLevel[PIN_BTN_F1_UP] = 0;
    ButtonDebouncer b;
    TEST_ASSERT_EQUAL_INT(0, countPresses(b, PIN_BTN_F1_UP, 3000));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_only_up_and_down_repeat_while_held);
    RUN_TEST(test_short_press_counts_once_and_bounce_not_at_all);
    RUN_TEST(test_key_held_at_power_up_is_ignored);
    return UNITY_END();
}
