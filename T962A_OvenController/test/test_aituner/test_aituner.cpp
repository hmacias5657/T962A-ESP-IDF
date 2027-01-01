#include "unity.h"
#include "AITuner.h"

void setUp(void) {}
void tearDown(void) {}

// --- selectZone mapping ---
void test_selectZone_preheat(void) {
    AITuner tuner;
    TEST_ASSERT_EQUAL_INT(0, tuner.selectZone(STAGE_PREHEAT));
}

void test_selectZone_soak(void) {
    AITuner tuner;
    TEST_ASSERT_EQUAL_INT(1, tuner.selectZone(STAGE_SOAK));
}

void test_selectZone_reflow(void) {
    AITuner tuner;
    TEST_ASSERT_EQUAL_INT(2, tuner.selectZone(STAGE_REFLOW));
}

void test_selectZone_hold_shares_reflow_gains(void) {
    AITuner tuner;
    TEST_ASSERT_EQUAL_INT(tuner.selectZone(STAGE_REFLOW), tuner.selectZone(STAGE_HOLD));
}

void test_selectZone_cooldown(void) {
    AITuner tuner;
    TEST_ASSERT_EQUAL_INT(3, tuner.selectZone(STAGE_COOLDOWN));
}

void test_selectZone_idle(void) {
    AITuner tuner;
    TEST_ASSERT_EQUAL_INT(4, tuner.selectZone(STAGE_IDLE));
}

void test_selectZone_complete(void) {
    AITuner tuner;
    TEST_ASSERT_EQUAL_INT(4, tuner.selectZone(STAGE_COMPLETE));
}

// --- Metrics: how well a stage followed its setpoint ---
static ZoneMetrics measure(const float* temps, const float* setpoints, int n) {
    AITuner tuner;
    ZoneMetrics m;
    tuner.resetMetrics(m);
    for (int i = 0; i < n; i++)
        tuner.updateMetrics(m, temps[i], setpoints[i]);
    return m;
}

void test_ramp_is_not_an_overshoot(void) {
    // Perfect tracking of a ramp from 25 to 125 °C
    float ramp[21];
    for (int i = 0; i < 21; i++)
        ramp[i] = 25.0f + 5.0f * i;
    ZoneMetrics m = measure(ramp, ramp, 21);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, m.maxOvershoot);
    PidGains g = {5.0f, 1.0f, 2.0f};
    AITuner().fineTuneZone(m, g);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, g.kp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, g.ki);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, g.kd);
}

void test_overshoot_is_measured_against_current_setpoint(void) {
    float temps[] = {100.0f, 116.0f, 124.0f, 131.0f};
    float setpoints[] = {100.0f, 110.0f, 120.0f, 130.0f};
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 6.0f, measure(temps, setpoints, 4).maxOvershoot);
}

void test_heat_up_before_reaching_setpoint_is_ignored(void) {
    float temps[] = {25.0f, 80.0f, 150.0f, 199.0f, 200.0f, 200.0f};
    float setpoints[] = {200.0f, 200.0f, 200.0f, 200.0f, 200.0f, 200.0f};
    ZoneMetrics m = measure(temps, setpoints, 6);
    TEST_ASSERT_EQUAL_INT(6, m.sampleCount);
    TEST_ASSERT_EQUAL_INT(3, m.settledCount);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, m.errorAbsSum);
}

void test_stage_that_never_settles_changes_nothing(void) {
    float temps[] = {25.0f, 40.0f, 60.0f, 80.0f};
    float setpoints[] = {200.0f, 200.0f, 200.0f, 200.0f};
    ZoneMetrics m = measure(temps, setpoints, 4);
    PidGains g = {5.0f, 1.0f, 2.0f};
    AITuner().fineTuneZone(m, g);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, g.kp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, g.ki);
}

void test_noise_is_not_an_oscillation(void) {
    float sp[8], noise[8], swing[8];
    for (int i = 0; i < 8; i++) {
        sp[i] = 200.0f;
        noise[i] = i % 2 ? 200.4f : 199.6f;
        swing[i] = i % 2 ? 202.0f : 198.0f;
    }
    TEST_ASSERT_EQUAL_INT(0, measure(noise, sp, 8).crossings);
    const ZoneMetrics m = measure(swing, sp, 8);
    TEST_ASSERT_EQUAL_INT(7, m.crossings);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -2.0f, m.errorMin);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, m.errorMax);
}

void test_constant_error_is_not_a_swing(void) {
    float sp[4], temps[4];
    for (int i = 0; i < 4; i++) {
        sp[i] = 200.0f;
        temps[i] = 198.5f;
    }
    const ZoneMetrics m = measure(temps, sp, 4);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -1.5f, m.errorMin);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -1.5f, m.errorMax);
}

// --- Fine-tuning ---
static ZoneMetrics settledMetrics(void) {
    ZoneMetrics m = {};
    m.sampleCount = m.settledCount = 100;
    m.settled = true;
    m.errorAbsSum = 50.0f;  // mean 0.5
    m.errorMin = -1.0f;
    m.errorMax = 0.5f;
    return m;
}

static void assertTuned(const ZoneMetrics& m, float kp, float ki, float kd) {
    PidGains g = {5.0f, 1.0f, 2.0f};
    AITuner().fineTuneZone(m, g);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, kp, g.kp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, ki, g.ki);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, kd, g.kd);
}

void test_fineTune_rules(void) {
    ZoneMetrics m = settledMetrics();
    assertTuned(m, 5.0f, 1.0f, 2.0f);  // stable: no change
    m.maxOvershoot = 5.0f;
    assertTuned(m, 4.75f, 1.0f, 2.1f);
    m = settledMetrics();
    m.errorAbsSum = 250.0f;  // mean 2.5
    assertTuned(m, 5.0f, 1.05f, 2.0f);
    m.crossings = 5;  // an oscillation also has a large mean error, but needs less gain
    m.errorMin = -4.0f;
    assertTuned(m, 4.75f, 1.0f, 2.2f);
    m = settledMetrics();
    m.crossings = 5;  // small swing
    assertTuned(m, 5.0f, 1.0f, 2.0f);
    m.crossings = 2;  // large, but not repeated
    m.errorMin = -4.0f;
    assertTuned(m, 5.0f, 1.0f, 2.0f);
    m = settledMetrics();
    m.settledCount = 1;  // one sample is enough
    m.errorAbsSum = 0.5f;
    m.maxOvershoot = 5.0f;
    assertTuned(m, 4.75f, 1.0f, 2.1f);
}

void test_fineTune_clamps(void) {
    ZoneMetrics m = settledMetrics();
    m.maxOvershoot = 50.0f;
    PidGains low = {0.05f, 0.0f, 0.0f};
    AITuner().fineTuneZone(m, low);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, FINE_TUNE_KP_MIN, low.kp);
    PidGains high = {500.0f, 500.0f, 500.0f};
    AITuner().fineTuneZone(m, high);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, FINE_TUNE_KP_MAX, high.kp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, FINE_TUNE_KI_MAX, high.ki);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, FINE_TUNE_KD_MAX, high.kd);
}

// --- Calibration results ---
void test_rate_lookup_uses_temperature_and_nearest_band(void) {
    const float rates[PID_ZONES] = {1.5f, 0.0f, 1.0f, 0.0f, 0.0f};
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.5f, rateForTemp(rates, 60.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.5f, rateForTemp(rates, 120.0f));  // not measured: cooler band
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, rateForTemp(rates, 180.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, rateForTemp(rates, 260.0f));
    const float hot[PID_ZONES] = {0.0f, 0.0f, 0.0f, 0.0f, 0.05f};
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.05f, rateForTemp(hot, 60.0f));  // only a hotter band
    const float cold[PID_ZONES] = {0.05f, 0.0f, 0.0f, 0.0f, 0.0f};
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.05f, rateForTemp(cold, 260.0f));
    const float none[PID_ZONES] = {};
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, rateForTemp(none, 100.0f));
}

static CalibData testCalib(void) {
    CalibData c = {{1.5f, 1.25f, 1.0f, 0.5f, 0.4f}, {0.0f, 0.5f, 1.0f, 2.0f, 2.5f}, 10000, 5000};
    return c;
}

void test_stage_gains_use_rate_at_stage_temperature(void) {
    ReflowRecipe r = {};
    r.preheatTemp = 150.0f;  // band 2
    r.soakTemp = 180.0f;     // band 2
    r.peakTemp = 235.0f;     // band 3
    AITuner::applyCalibration(r, testCalib());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.0f, r.heaterGains[0].kp);   // 50 / (1.0 * 10)
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.0f, r.heaterGains[1].kp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, r.heaterGains[2].kp);  // 50 / (0.5 * 10)
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.0f, r.coolingGains[3].kp);  // 50 / (2.0 * 5): own dead time
    for (int z = 0; z < PID_ZONES; z++)
        TEST_ASSERT_TRUE(r.coolingGains[z].ki == 0.0f && r.coolingGains[z].kd == 0.0f);
}

void test_incomplete_calibration_keeps_defaults(void) {
    ReflowRecipe r = {};
    r.preheatTemp = r.soakTemp = r.peakTemp = 150.0f;
    CalibData none = {};
    AITuner::applyCalibration(r, none);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, DEFAULT_KP, r.heaterGains[0].kp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, DEFAULT_COOLING_KP, r.coolingGains[0].kp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, AITuner::feedforward(none, 1.0f, 100.0f));
    // Rates without dead times
    CalibData rates = testCalib();
    rates.coolDeadTimeMs = 0;  // uses that of heating
    AITuner::applyCalibration(r, rates);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.0f, r.coolingGains[0].kp);  // 50 / (1.0 * 10)
    rates.heatDeadTimeMs = 0;
    rates.heatRate[2] = 0.5f;
    AITuner::applyCalibration(r, rates);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, r.heaterGains[0].kp);  // 50 / (0.5 * 10)
}

void test_feedforward_uses_rate_at_current_temperature(void) {
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.4f, AITuner::feedforward(testCalib(), 0.75f, 60.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.6f, AITuner::feedforward(testCalib(), 0.75f, 180.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, FF_CAP_PCT, AITuner::feedforward(testCalib(), 3.0f, 180.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, AITuner::feedforward(testCalib(), -1.0f, 180.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.04f, AITuner::feedforward(testCalib(), 0.05f, 180.0f));
}

// --- Gains from calibration, in percent of full power ---
void test_gains_from_step_response(void) {
    PidGains g = AITuner::gainsFromStepResponse(10.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.0f, g.kp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0625f, g.ki);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, g.kd);
    // Missing measurements still give gains within the limits
    g = AITuner::gainsFromStepResponse(0.0f, 0.0f);
    TEST_ASSERT_TRUE(g.kp <= FINE_TUNE_KP_MAX && g.ki <= FINE_TUNE_KI_MAX);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_selectZone_preheat);
    RUN_TEST(test_selectZone_soak);
    RUN_TEST(test_selectZone_reflow);
    RUN_TEST(test_selectZone_hold_shares_reflow_gains);
    RUN_TEST(test_selectZone_cooldown);
    RUN_TEST(test_selectZone_idle);
    RUN_TEST(test_selectZone_complete);
    RUN_TEST(test_fineTune_clamps);
    RUN_TEST(test_gains_from_step_response);
    RUN_TEST(test_ramp_is_not_an_overshoot);
    RUN_TEST(test_overshoot_is_measured_against_current_setpoint);
    RUN_TEST(test_heat_up_before_reaching_setpoint_is_ignored);
    RUN_TEST(test_stage_that_never_settles_changes_nothing);
    RUN_TEST(test_noise_is_not_an_oscillation);
    RUN_TEST(test_constant_error_is_not_a_swing);
    RUN_TEST(test_fineTune_rules);
    RUN_TEST(test_rate_lookup_uses_temperature_and_nearest_band);
    RUN_TEST(test_stage_gains_use_rate_at_stage_temperature);
    RUN_TEST(test_incomplete_calibration_keeps_defaults);
    RUN_TEST(test_feedforward_uses_rate_at_current_temperature);
    return UNITY_END();
}
