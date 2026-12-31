#include "unity.h"
#include "OvenSim.h"

void setUp(void) {}
void tearDown(void) {}

// Ovens that differ in power, heat loss and speed. The gains must suit all of them.
struct NamedOven {
    const char* name;
    OvenModel model;
};
static const NamedOven OVENS[] = {
    {"typical", {1.5f, 300.0f, 12.0f, 2.0f, 3.0f, 3.0f}},
    {"weak", {1.0f, 290.0f, 12.0f, 2.0f, 3.0f, 3.0f}},
    {"strong", {2.5f, 400.0f, 12.0f, 2.0f, 3.0f, 3.0f}},
    {"slow", {1.5f, 300.0f, 20.0f, 4.0f, 6.0f, 3.0f}},
};

static ReflowRecipe bake(float temp) {
    ReflowRecipe r = {};
    r.preheatTemp = r.soakTemp = r.peakTemp = temp;
    r.reflowTimeSec = 1800;
    AITuner::setDefaultGains(r);
    return r;
}

// Slow enough for the typical oven to follow
static ReflowRecipe reflow(void) {
    ReflowRecipe r = {};
    r.preheatTemp = 150.0f;
    r.soakTemp = 180.0f;
    r.peakTemp = 220.0f;
    r.rampTimeSec = 150;
    r.soakTimeSec = 90;
    r.reflowTimeSec = 100;
    r.holdTimeSec = 20;
    AITuner::setDefaultGains(r);
    return r;
}

static void checkBake(const NamedOven& o, const ReflowRecipe& r, float maxOvershoot,
                      const CalibData* calib = nullptr) {
    SimResult s = runRecipe(r, o.model, 900.0f, 1800.0f, calib);
    TEST_ASSERT_EQUAL_INT_MESSAGE(STOP_NONE, s.stop, o.name);
    TEST_ASSERT_TRUE_MESSAGE(s.overshoot < maxOvershoot, o.name);
    TEST_ASSERT_TRUE_MESSAGE(s.holdErrorMax < 1.0f, o.name);
    TEST_ASSERT_TRUE_MESSAGE(s.holdPowerSwing < 0.1f, o.name); // steady power, not on/off
}

void test_bake_holds_temperature_with_default_gains(void) {
    for (const NamedOven& o : OVENS) {
        checkBake(o, bake(60.0f), 8.0f);
        checkBake(o, bake(150.0f), 3.0f);
        checkBake(o, bake(220.0f), 3.0f);
    }
}

void test_bake_holds_temperature_after_calibration(void) {
    for (const NamedOven& o : OVENS) {
        ReflowRecipe r = bake(150.0f);
        CalibData c = runCalibration(o.model, 235.0f);
        AITuner::applyCalibration(r, c);
        checkBake(o, r, 5.0f, &c);
    }
}

void test_reflow_reaches_peak_without_large_overshoot(void) {
    SimResult s = runRecipe(reflow(), OVENS[0].model);
    TEST_ASSERT_EQUAL_INT(STOP_NONE, s.stop);
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 220.0f, s.peak);
    TEST_ASSERT_TRUE(s.overshoot < 5.0f);
}

void test_cooldown_reaches_its_end_temperature(void) {
    SimResult s = runRecipe(reflow(), OVENS[0].model);
    TEST_ASSERT_TRUE(s.endTemp <= COOLDOWN_END_C);
    TEST_ASSERT_TRUE(s.duration < 360.0f + 60.0f + COOLDOWN_EXTRA_MAX_SEC);
}

void test_safety_checks_do_not_stop_a_normal_run(void) {
    for (const NamedOven& o : OVENS)
        TEST_ASSERT_EQUAL_INT_MESSAGE(STOP_NONE, runRecipe(reflow(), o.model).stop, o.name);
}

void test_dead_heater_is_detected_during_a_run(void) {
    OvenModel dead = OVENS[0].model;
    dead.heatRate = 0.0f;
    SimResult s = runRecipe(reflow(), dead);
    TEST_ASSERT_EQUAL_INT(STOP_NO_HEATING, s.stop);
    TEST_ASSERT_TRUE(s.duration < 150.0f);
}

// The default recipe of the "Create Recipe" menu is too fast for most of these ovens
static ReflowRecipe fastReflow(void) {
    ReflowRecipe r = reflow();
    r.rampTimeSec = 90;
    r.soakTimeSec = 60;
    r.reflowTimeSec = 45;
    r.holdTimeSec = 10;
    return r;
}

void test_every_oven_reaches_the_peak(void) {
    for (const NamedOven& o : OVENS) {
        SimResult s = runRecipe(fastReflow(), o.model);
        TEST_ASSERT_EQUAL_INT_MESSAGE(STOP_NONE, s.stop, o.name);
        TEST_ASSERT_TRUE_MESSAGE(s.peak >= 217.0f, o.name);
        TEST_ASSERT_TRUE_MESSAGE(s.peak <= 226.0f, o.name);
        TEST_ASSERT_TRUE_MESSAGE(s.timeNearPeak < 120.0f, o.name);
    }
}

void test_every_oven_reaches_the_peak_after_calibration(void) {
    for (const NamedOven& o : OVENS) {
        CalibData c = runCalibration(o.model, 220.0f);
        ReflowRecipe r = fastReflow();
        AITuner::applyCalibration(r, c);
        SimResult s = runRecipe(r, o.model, 0.0f, 0.0f, &c);
        TEST_ASSERT_EQUAL_INT_MESSAGE(STOP_NONE, s.stop, o.name);
        TEST_ASSERT_TRUE_MESSAGE(s.peak >= 217.0f, o.name);
        TEST_ASSERT_TRUE_MESSAGE(s.peak <= 230.0f, o.name);
    }
}

void test_strong_oven_is_not_slowed_down(void) {
    SimResult s = runRecipe(reflow(), OVENS[2].model);
    TEST_ASSERT_TRUE(s.duration - s.profileTime < 10.0f);
}

void test_oven_that_cannot_reach_the_peak_is_stopped(void) {
    OvenModel tooWeak = OVENS[1].model;
    tooWeak.maxTemp = 205.0f;
    SimResult s = runRecipe(fastReflow(), tooWeak);
    TEST_ASSERT_EQUAL_INT(STOP_TOO_SLOW, s.stop);
    TEST_ASSERT_TRUE(s.duration < 205.0f + REFLOW_MAX_WAIT_SEC + 10.0f);
}

// The oven heats at up to heatRate, less when hot, and cools faster with the fan
void test_calibration_measures_the_oven(void) {
    const OvenModel& m = OVENS[0].model;
    CalibData c = runCalibration(m, 235.0f);
    TEST_ASSERT_TRUE(c.heatRate[0] > 0.7f * m.heatRate && c.heatRate[0] <= m.heatRate);
    TEST_ASSERT_TRUE(c.heatRate[3] > 0.2f && c.heatRate[3] < c.heatRate[0]);
    TEST_ASSERT_TRUE(c.coolRate[3] > c.coolRate[1] && c.coolRate[1] > 0.5f);
    TEST_ASSERT_TRUE(c.heatDeadTimeMs > 5000 && c.heatDeadTimeMs < 20000);
    TEST_ASSERT_TRUE(c.coolDeadTimeMs > 2000 && c.coolDeadTimeMs < 40000);
}

// The limits count from the start of each phase, not from power-up
void test_calibration_ends_if_the_oven_does_not_respond(void) {
    CalibrationTest test;
    uint32_t now = 9000000;
    test.start(235.0f, now);
    int steps = 0;
    while (!test.isCooling() && steps < 1000) {
        test.step(150.0f, now += 2000);
        steps++;
    }
    TEST_ASSERT_INT_WITHIN(1, CALIB_TEST_TIMEOUT_SECS / 2, steps);
    for (steps = 0; !test.isDone() && steps < 1000; steps++)
        test.step(150.0f, now += 2000);
    TEST_ASSERT_INT_WITHIN(1, CALIB_COOL_TIMEOUT_SECS / 2, steps);
}

void test_new_calibration_starts_without_old_results(void) {
    CalibrationTest test;
    test.start(235.0f, 0);
    test.step(50.0f, 2000);
    test.step(56.0f, 4000);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 3.0f, test.data().heatRate[0]);
    TEST_ASSERT_EQUAL_UINT32(4000, test.data().heatDeadTimeMs);
    test.start(235.0f, 10000);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, test.data().heatRate[0]);
    TEST_ASSERT_EQUAL_UINT32(0, test.data().heatDeadTimeMs);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_bake_holds_temperature_with_default_gains);
    RUN_TEST(test_bake_holds_temperature_after_calibration);
    RUN_TEST(test_reflow_reaches_peak_without_large_overshoot);
    RUN_TEST(test_cooldown_reaches_its_end_temperature);
    RUN_TEST(test_safety_checks_do_not_stop_a_normal_run);
    RUN_TEST(test_dead_heater_is_detected_during_a_run);
    RUN_TEST(test_every_oven_reaches_the_peak);
    RUN_TEST(test_every_oven_reaches_the_peak_after_calibration);
    RUN_TEST(test_strong_oven_is_not_slowed_down);
    RUN_TEST(test_oven_that_cannot_reach_the_peak_is_stopped);
    RUN_TEST(test_calibration_measures_the_oven);
    RUN_TEST(test_calibration_ends_if_the_oven_does_not_respond);
    RUN_TEST(test_new_calibration_starts_without_old_results);
    return UNITY_END();
}
