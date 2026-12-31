#include "unity.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "Buzzer.h"
#include "Config.h"

void setUp(void) {
    g_stubTimeUs = 1000000;
    g_stubGpioLevel[PIN_BUZZER] = 0;
}
void tearDown(void) {}

struct Heard {
    int onMs;
    int beeps;
};

static Heard listen(Buzzer& b, int ms) {
    Heard h = {0, 0};
    uint32_t last = g_stubGpioLevel[PIN_BUZZER];
    for (int i = 0; i < ms; i += 10) {
        b.update();
        uint32_t now = g_stubGpioLevel[PIN_BUZZER];
        if (now) {
            h.onMs += 10;
            if (!last)
                h.beeps++;
        }
        last = now;
        g_stubTimeUs += 10000;
    }
    return h;
}

void test_every_pattern_except_the_alarm_ends_silent(void) {
    const BuzzerPattern patterns[] = {BUZZER_BUTTON_CLICK, BUZZER_STAGE_CHANGE,
                                      BUZZER_CYCLE_COMPLETE, BUZZER_ERROR};
    const int beeps[] = {1, 1, 5, 5};
    for (int i = 0; i < 4; i++) {
        Buzzer b;
        b.play(patterns[i]);
        TEST_ASSERT_EQUAL_INT(beeps[i], listen(b, 5000).beeps);
        TEST_ASSERT_EQUAL_UINT32(0, g_stubGpioLevel[PIN_BUZZER]);
        TEST_ASSERT_FALSE(b.isPlaying());
    }
}

// The next update can come late, after the end of the pattern
void test_pattern_ends_silent_after_a_delay(void) {
    Buzzer b;
    b.play(BUZZER_CYCLE_COMPLETE);
    b.update();
    TEST_ASSERT_EQUAL_UINT32(1, g_stubGpioLevel[PIN_BUZZER]);
    g_stubTimeUs += 10000000;
    b.update();
    TEST_ASSERT_EQUAL_UINT32(0, g_stubGpioLevel[PIN_BUZZER]);
}

void test_alarm_continues_until_stopped(void) {
    Buzzer b;
    b.play(BUZZER_ESTOP_ALARM);
    TEST_ASSERT_EQUAL_INT(300, listen(b, 60000).beeps);
    b.update();
    TEST_ASSERT_EQUAL_UINT32(1, g_stubGpioLevel[PIN_BUZZER]);
    b.stop();
    TEST_ASSERT_EQUAL_UINT32(0, g_stubGpioLevel[PIN_BUZZER]);
    TEST_ASSERT_EQUAL_INT(0, listen(b, 1000).beeps);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_every_pattern_except_the_alarm_ends_silent);
    RUN_TEST(test_pattern_ends_silent_after_a_delay);
    RUN_TEST(test_alarm_continues_until_stopped);
    return UNITY_END();
}
