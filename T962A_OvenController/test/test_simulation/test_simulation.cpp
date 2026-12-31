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

// Gains as a calibration test would set them. Values are rough on purpose.
static void calibrate(ReflowRecipe& r, const OvenModel& m) {
    PidGains g = AITuner::gainsFromStepResponse(m.elementLag * 0.6f + m.deadTime + m.sensorLag,
                                                m.heatRate * 0.8f);
    for (int z = 0; z < PID_ZONES; z++)
        r.heaterGains[z] = g;
}

static void checkBake(const NamedOven& o, const ReflowRecipe& r, float maxOvershoot) {
    SimResult s = runRecipe(r, o.model, 900.0f, 1800.0f);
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
        calibrate(r, o.model);
        checkBake(o, r, 5.0f);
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

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_bake_holds_temperature_with_default_gains);
    RUN_TEST(test_bake_holds_temperature_after_calibration);
    RUN_TEST(test_reflow_reaches_peak_without_large_overshoot);
    RUN_TEST(test_cooldown_reaches_its_end_temperature);
    RUN_TEST(test_safety_checks_do_not_stop_a_normal_run);
    RUN_TEST(test_dead_heater_is_detected_during_a_run);
    return UNITY_END();
}
