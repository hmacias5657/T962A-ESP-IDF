// The calibration test and what it changes in the recipes
#include "unity.h"
#include "AITuner.h"
#include "CalibrationTest.h"
#include "RecipeCalibration.h"
#include <cstring>

void setUp(void) {}
void tearDown(void) {}

// Steps every 2 s. The temperature stays the same for the dead time, then changes at the given
// rate. Returns the seconds until the phase ends.
static int runPhase(CalibrationTest& test, uint32_t& nowMs, float& temp, int deadSec, float rate) {
    const bool cooling = test.isCooling();
    for (int t = 2; t <= 1000; t += 2) {
        nowMs += 2000;
        if (t > deadSec)
            temp += 2.0f * rate;
        test.step(temp, nowMs);
        if (test.isDone() || test.isCooling() != cooling)
            return t;
    }
    return -1;
}

void test_temperature_bands(void) {
    const float limits[] = {CALIB_ZONE_0_MAX, CALIB_ZONE_1_MAX, CALIB_ZONE_2_MAX, CALIB_ZONE_3_MAX};
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(i, tempBand(limits[i] - 0.1f));
        TEST_ASSERT_EQUAL_INT(i + 1, tempBand(limits[i]));
    }
}

void test_rates_and_dead_times_are_measured(void) {
    CalibrationTest test;
    uint32_t now = 1000000;
    float temp = 25.0f;
    test.start(200.0f, now);
    test.step(temp, now);
    TEST_ASSERT_EQUAL_INT(194, runPhase(test, now, temp, 8, 1.0f));  // to 10 °C above the peak
    TEST_ASSERT_TRUE(test.isCooling());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 211.0f, temp);
    TEST_ASSERT_EQUAL_UINT32(194, test.elapsedSec());
    TEST_ASSERT_EQUAL_INT(50, runPhase(test, now, temp, 4, -2.0f));
    TEST_ASSERT_TRUE(test.isDone());
    const CalibData& d = test.data();
    TEST_ASSERT_EQUAL_UINT32(10000, d.heatDeadTimeMs);
    TEST_ASSERT_EQUAL_UINT32(6000, d.coolDeadTimeMs);
    for (int z = 0; z < 4; z++)
        TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, d.heatRate[z]);
    TEST_ASSERT_TRUE(d.heatRate[4] == 0.0f);
    for (int z = 1; z < 4; z++)
        TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.0f, d.coolRate[z]);
    TEST_ASSERT_TRUE(d.coolRate[0] == 0.0f);
}

void test_hottest_band_ends_the_heating(void) {
    CalibrationTest test;
    uint32_t now = 0;
    float temp = 25.0f;
    test.start(270.0f, now);
    runPhase(test, now, temp, 0, 1.0f);
    TEST_ASSERT_TRUE(test.isCooling());
    TEST_ASSERT_FLOAT_WITHIN(2.0f, CALIB_ZONE_3_MAX, temp);
    TEST_ASSERT_EQUAL_INT(4, test.band());
}

void test_oven_without_response_reaches_the_time_limits(void) {
    CalibrationTest test;
    uint32_t now = 1000000;
    float temp = 150.0f;
    test.start(200.0f, now);
    TEST_ASSERT_EQUAL_INT(CALIB_TEST_TIMEOUT_SECS, runPhase(test, now, temp, 1000, 0.0f));
    TEST_ASSERT_EQUAL_INT(CALIB_COOL_TIMEOUT_SECS, runPhase(test, now, temp, 1000, 0.0f));
    TEST_ASSERT_EQUAL_UINT32(0, test.data().heatDeadTimeMs);
    TEST_ASSERT_EQUAL_UINT32(0, test.data().coolDeadTimeMs);
}

void test_second_calibration_starts_clean(void) {
    CalibrationTest test;
    uint32_t now = 1000000;
    float temp = 25.0f;
    test.start(200.0f, now);
    runPhase(test, now, temp, 0, 1.0f);
    test.start(200.0f, now);
    TEST_ASSERT_FALSE(test.isCooling() || test.isDone());
    TEST_ASSERT_EQUAL_UINT32(0, test.elapsedSec());
    TEST_ASSERT_EQUAL_INT(0, test.band());
    test.step(25.0f, now + 2000);
    TEST_ASSERT_TRUE(test.currentRate() == 0.0f);  // no rate from a temperature of the first test
    TEST_ASSERT_TRUE(test.data().heatRate[0] == 0.0f);
}

static ReflowRecipe sample(void) {
    ReflowRecipe r = {};
    strcpy(r.name, "Test");
    r.preheatTemp = 150.0f;  // band 2
    r.soakTemp = 180.0f;     // band 2
    r.peakTemp = 230.0f;     // band 3
    r.rampTimeSec = 77;
    r.soakTimeSec = 60;
    r.reflowTimeSec = 66;
    AITuner::setDefaultGains(r);
    return r;
}

static void assertTimes(const ReflowRecipe& r, const float (&rates)[PID_ZONES], int ramp,
                        int reflow) {
    int newRamp = -1, newReflow = -1;
    calibratedTimes(r, rates, newRamp, newReflow);
    TEST_ASSERT_EQUAL_INT(ramp, newRamp);
    TEST_ASSERT_EQUAL_INT(reflow, newReflow);
}

void test_times_follow_the_measured_rates(void) {
    // Average of all bands on the way, with 20% reserve
    assertTimes(sample(), {1.5f, 1.0f, 0.5f, 0.3f, 9.0f}, 150, 150);  // 125 / 1.0, 50 / 0.4
    assertTimes(sample(), {1.5f, 0.0f, 0.5f, 0.0f, 9.0f}, 150, 120);  // bands not measured
    assertTimes(sample(), {0.0f, 0.0f, 0.05f, 0.0f, 0.0f}, 3000, 1200);
    assertTimes(sample(), {99.0f, 99.0f, 99.0f, 99.0f, 99.0f}, 5, 5);  // shortest time
}

void test_times_stay_if_nothing_is_known(void) {
    assertTimes(sample(), {0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, 77, 66);
    ReflowRecipe flat = sample();
    flat.preheatTemp = 25.0f;  // no rise at all
    flat.soakTemp = flat.peakTemp;
    assertTimes(flat, {1.0f, 1.0f, 1.0f, 1.0f, 1.0f}, 77, 66);
}

void test_calibration_changes_every_recipe(void) {
    const CalibData calib = {{1.5f, 1.0f, 0.5f, 0.3f, 0.3f}, {1.0f, 1.0f, 1.0f, 1.0f, 1.0f}, 10000,
                             5000};
    ReflowRecipe r[3] = {sample(), sample(), sample()};
    calibrateRecipes(r, 2, calib, 4);
    for (int i = 0; i < 2; i++) {
        TEST_ASSERT_EQUAL_INT(150, r[i].rampTimeSec);
        TEST_ASSERT_EQUAL_INT(150, r[i].reflowTimeSec);
        TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, r[i].heaterGains[0].kp);  // 50 / (0.5 * 10)
        TEST_ASSERT_EQUAL_UINT32(4, r[i].tuneSeq);
    }
    TEST_ASSERT_EQUAL_INT(77, r[2].rampTimeSec);  // not in the list
    // Times stay within the limits of the menus
    const CalibData slow = {{0.05f, 0.05f, 0.05f, 0.05f, 0.05f}, {}, 10000, 0};
    calibrateRecipes(r, 1, slow, 5);
    TEST_ASSERT_EQUAL_INT(MAX_RAMP_SEC, r[0].rampTimeSec);
    TEST_ASSERT_EQUAL_INT(MAX_REFLOW_SEC, r[0].reflowTimeSec);
}

void test_newer_gains_are_not_overwritten(void) {
    const CalibData calib = {{1.0f, 1.0f, 1.0f, 1.0f, 1.0f}, {}, 10000, 0};
    ReflowRecipe r = sample();
    r.tuneSeq = 2;
    applyNewerCalibration(r, calib, 2);
    TEST_ASSERT_TRUE(r.heaterGains[0].kp == DEFAULT_KP);
    applyNewerCalibration(r, calib, 3);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.0f, r.heaterGains[0].kp);
    TEST_ASSERT_EQUAL_UINT32(3, r.tuneSeq);
    TEST_ASSERT_EQUAL_INT(77, r.rampTimeSec);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_temperature_bands);
    RUN_TEST(test_rates_and_dead_times_are_measured);
    RUN_TEST(test_hottest_band_ends_the_heating);
    RUN_TEST(test_oven_without_response_reaches_the_time_limits);
    RUN_TEST(test_second_calibration_starts_clean);
    RUN_TEST(test_times_follow_the_measured_rates);
    RUN_TEST(test_times_stay_if_nothing_is_known);
    RUN_TEST(test_calibration_changes_every_recipe);
    RUN_TEST(test_newer_gains_are_not_overwritten);
    return UNITY_END();
}
