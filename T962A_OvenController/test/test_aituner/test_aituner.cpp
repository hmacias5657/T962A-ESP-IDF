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

// --- Gain scheduling ---
void test_scheduleHeaterGains(void) {
    AITuner tuner;
    PidGains zoneGains[5] = {
        {1.0f, 0.1f, 0.05f},
        {2.0f, 0.2f, 0.10f},
        {3.0f, 0.3f, 0.15f},
        {4.0f, 0.4f, 0.20f},
        {5.0f, 0.5f, 0.25f}
    };
    PidGains result = tuner.scheduleHeaterGains(zoneGains, 2);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 3.0f, result.kp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.3f, result.ki);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.15f, result.kd);
}

void test_scheduleCoolingGains(void) {
    AITuner tuner;
    PidGains zoneGains[5] = {
        {1.0f, 0.1f, 0.05f},
        {2.0f, 0.2f, 0.10f},
        {3.0f, 0.3f, 0.15f},
        {4.0f, 0.4f, 0.20f},
        {5.0f, 0.5f, 0.25f}
    };
    PidGains result = tuner.scheduleCoolingGains(zoneGains, 3);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 4.0f, result.kp);
}

// --- Dead time ---
void test_deadTime_getSet(void) {
    AITuner tuner;
    tuner.setDeadTime(1.5f, 2.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.5f, tuner.getHeatDeadTime());
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.5f, tuner.getCoolDeadTime());
}

// --- resetMetrics ---
void test_resetMetrics(void) {
    AITuner tuner;
    ZoneMetrics m;
    tuner.resetMetrics(m, 200.0f, 30);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -999.0f, m.peakTemp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 200.0f, m.setpoint);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, m.steadyError);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, m.oscillationAmp);
    TEST_ASSERT_EQUAL_INT(0, m.sampleCount);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 999.0f, m.tempMin);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -999.0f, m.tempMax);
    TEST_ASSERT_EQUAL_UINT32(30, m.entryTimeSec);
    TEST_ASSERT_FALSE(m.settled);
}

// --- updateMetrics peak tracking ---
void test_updateMetrics_peakTracking(void) {
    AITuner tuner;
    ZoneMetrics m;
    tuner.resetMetrics(m, 200.0f, 0);

    tuner.updateMetrics(m, 100.0f, 200.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f, m.peakTemp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f, m.tempMax);

    tuner.updateMetrics(m, 150.0f, 200.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 150.0f, m.peakTemp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 150.0f, m.tempMax);

    tuner.updateMetrics(m, 120.0f, 200.0f, 1.0f);
    // peakTemp should still be 150 (not updated for non-peaks)
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 150.0f, m.peakTemp);
    // tempMax should still be 150
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 150.0f, m.tempMax);
    // tempMin should be 120
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f, m.tempMin);
}

// --- updateMetrics oscillation detection ---
void test_updateMetrics_oscillation(void) {
    AITuner tuner;
    ZoneMetrics m;
    tuner.resetMetrics(m, 200.0f, 0);

    // Simulate oscillating temperature: up, down, up, down, up
    // Each pair creates a zero crossing of the slope
    float temps[] = {190.0f, 210.0f, 185.0f, 215.0f, 180.0f};
    for (int i = 0; i < 5; i++) {
        tuner.updateMetrics(m, temps[i], 200.0f, 1.0f);
    }
    // Should have detected at least 4 zero crossings
    // Slopes: 20, -25, 30, -35 → 4 sign changes after prevSlope is set
    TEST_ASSERT_TRUE(m.zeroCrossCount >= 3);
}

// --- updateMetrics settling ---
void test_updateMetrics_settling(void) {
    AITuner tuner;
    ZoneMetrics m;
    tuner.resetMetrics(m, 200.0f, 0);

    // Temperature enters settle band (±2°C of setpoint 200.0)
    tuner.updateMetrics(m, 199.0f, 200.0f, 1.0f);
    TEST_ASSERT_TRUE(m.settled);
    TEST_ASSERT_TRUE(m.settlingTime > 0.0f);
}

// --- fineTune overshoot reduces Kp ---
void test_fineTune_overshoot_reducesKp(void) {
    AITuner tuner;
    PidGains g = {5.0f, 1.0f, 2.0f};
    ZoneMetrics m = {};
    m.peakTemp = 240.0f;   // overshoot = 5°C > FINE_TUNE_OVERSHOOT_C (3.0)
    m.setpoint = 235.0f;
    m.sampleCount = 100;
    m.errorAbsSum = 50.0f;
    m.zeroCrossCount = 0;  // no oscillation
    m.settled = true;
    m.tempMin = 230.0f;
    m.tempMax = 240.0f;

    tuner.fineTuneZone(m, g);
    // Kp should decrease: 5.0 * (1 - 0.05) = 4.75
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 4.75f, g.kp);
}

// --- fineTune steady error increases Ki ---
void test_fineTune_steadyError_increasesKi(void) {
    AITuner tuner;
    PidGains g = {5.0f, 1.0f, 2.0f};
    ZoneMetrics m = {};
    m.peakTemp = 235.0f;   // no overshoot
    m.setpoint = 235.0f;
    m.sampleCount = 100;
    m.errorAbsSum = 250.0f; // avg error = 2.5 > FINE_TUNE_STEADY_ERROR_C (2.0)
    m.zeroCrossCount = 0;
    m.settled = true;
    m.tempMin = 233.0f;
    m.tempMax = 236.0f;

    tuner.fineTuneZone(m, g);
    // Ki should increase: 1.0 * (1 + 0.05) = 1.05
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.05f, g.ki);
}

// --- fineTune oscillation damps ---
void test_fineTune_oscillation_damps(void) {
    AITuner tuner;
    PidGains g = {5.0f, 1.0f, 2.0f};
    ZoneMetrics m = {};
    m.peakTemp = 237.0f;   // 2°C overshoot (below threshold)
    m.setpoint = 235.0f;
    m.sampleCount = 100;
    m.errorAbsSum = 100.0f;
    m.zeroCrossCount = 5;   // > 2, triggers oscillation
    m.settled = true;
    m.tempMin = 230.0f;     // range = 7 > FINE_TUNE_OSCILLATION_C (3.0)
    m.tempMax = 237.0f;

    tuner.fineTuneZone(m, g);
    // Kp should decrease: 5.0 * 0.95 = 4.75
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 4.75f, g.kp);
    // Kd should increase: 2.0 * 1.10 = 2.20
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.20f, g.kd);
}

// --- fineTune clamps gains ---
void test_fineTune_clamps(void) {
    AITuner tuner;
    PidGains g = {0.05f, 0.001f, 0.001f};  // Very low gains
    ZoneMetrics m = {};
    m.peakTemp = 300.0f;   // Huge overshoot
    m.setpoint = 235.0f;
    m.sampleCount = 100;
    m.errorAbsSum = 500.0f;  // Huge steady error
    m.zeroCrossCount = 0;
    m.settled = false;       // Not settled → also reduces Ki
    m.tempMin = 230.0f;
    m.tempMax = 300.0f;

    tuner.fineTuneZone(m, g);
    // Gains should be clamped to minimums
    TEST_ASSERT_TRUE(g.kp >= FINE_TUNE_KP_MIN);
    TEST_ASSERT_TRUE(g.ki >= FINE_TUNE_KI_MIN);
    TEST_ASSERT_TRUE(g.kd >= FINE_TUNE_KD_MIN);
    TEST_ASSERT_TRUE(g.kp <= FINE_TUNE_KP_MAX);
    TEST_ASSERT_TRUE(g.ki <= FINE_TUNE_KI_MAX);
    TEST_ASSERT_TRUE(g.kd <= FINE_TUNE_KD_MAX);
}

// --- fineTune no change when stable ---
void test_fineTune_noChange_whenStable(void) {
    AITuner tuner;
    PidGains g = {5.0f, 1.0f, 2.0f};
    PidGains original = g;
    ZoneMetrics m = {};
    m.peakTemp = 235.5f;    // Tiny overshoot (0.5 < 3.0 threshold)
    m.setpoint = 235.0f;
    m.sampleCount = 100;
    m.errorAbsSum = 50.0f;  // avg = 0.5 < 2.0 threshold
    m.zeroCrossCount = 0;   // no oscillation
    m.settled = true;
    m.tempMin = 234.0f;
    m.tempMax = 235.5f;     // range = 1.5 < 3.0 threshold

    tuner.fineTuneZone(m, g);
    // All gains should remain unchanged
    TEST_ASSERT_FLOAT_WITHIN(0.001f, original.kp, g.kp);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, original.ki, g.ki);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, original.kd, g.kd);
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
    RUN_TEST(test_scheduleHeaterGains);
    RUN_TEST(test_scheduleCoolingGains);
    RUN_TEST(test_deadTime_getSet);
    RUN_TEST(test_resetMetrics);
    RUN_TEST(test_updateMetrics_peakTracking);
    RUN_TEST(test_updateMetrics_oscillation);
    RUN_TEST(test_updateMetrics_settling);
    RUN_TEST(test_fineTune_overshoot_reducesKp);
    RUN_TEST(test_fineTune_steadyError_increasesKi);
    RUN_TEST(test_fineTune_oscillation_damps);
    RUN_TEST(test_fineTune_clamps);
    RUN_TEST(test_fineTune_noChange_whenStable);
    RUN_TEST(test_gains_from_step_response);
    return UNITY_END();
}
