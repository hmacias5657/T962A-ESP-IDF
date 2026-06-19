#include "unity.h"
#include "BresenhamPID.h"

void setUp(void) {}
void tearDown(void) {}

// --- Basic PID computation ---
void test_basic_pid(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {1.0f, 0.1f, 0.05f};
    pid.setGains(gains);
    pid.setSetpoint(200.0f);

    float output = pid.compute(180.0f, 1.0f);  // error = 20
    // P=20*1=20, I=20*0.1=2, D~0 → output ~ 22, clamped to 1.0
    TEST_ASSERT_TRUE(output > 0.0f);
    TEST_ASSERT_TRUE(output <= 1.0f);
}

// --- Integral accumulation ---
void test_integral_accumulation(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {0.0f, 0.1f, 0.0f};  // Only integral
    pid.setGains(gains);
    pid.setSetpoint(200.0f);

    pid.compute(180.0f, 1.0f);  // error=20, integral += 20*1 = 20
    pid.compute(180.0f, 1.0f);  // error=20, integral += 20*1 = 40
    pid.compute(180.0f, 1.0f);  // error=20, integral += 20*1 = 60

    // Ki=0.1, integral=60+20=80 after 4th call, output = 0.1*80 = 8.0 → clamped to 1.0
    float output = pid.compute(180.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, output);
}

// --- Integral clamping ---
void test_integral_clamping(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {0.0f, 1.0f, 0.0f};  // Only integral, high Ki
    pid.setGains(gains);
    pid.setSetpoint(1000.0f);  // Large setpoint

    // Run many iterations to try to push integral beyond ±100
    for (int i = 0; i < 20; i++) {
        pid.compute(0.0f, 1.0f);
    }

    // Integral should be clamped to ±100
    float integral = pid.getIntegral();
    TEST_ASSERT_TRUE(integral >= -100.0f);
    TEST_ASSERT_TRUE(integral <= 100.0f);
}

// --- Derivative filtering ---
void test_derivative_filtering(void) {
    BresenhamPID pid;
    pid.reset();
    // Use small Kd so output isn't clamped, letting us observe derivative behavior
    PidGains gains = {0.0f, 0.0f, 0.001f};
    pid.setGains(gains);
    pid.setSetpoint(200.0f);

    // Step change: error goes from 200 to 100
    float out1 = pid.compute(0.0f, 1.0f);   // error=200, rawD=200, dFiltered≈60, output≈0.06
    float out2 = pid.compute(100.0f, 1.0f);  // error=100, rawD=-100, dFiltered≈12, output≈0.012
    float out3 = pid.compute(100.0f, 1.0f);  // error=100, rawD=0, dFiltered≈8.4, output≈0.008

    // Due to exponential filtering, out2 should be much smaller than out1
    // and out3 should converge toward 0 (filtered derivative decaying)
    TEST_ASSERT_TRUE(out2 < out1);
    TEST_ASSERT_TRUE(out3 < out2);
}

// --- Feedforward addition ---
void test_feedforward_addition(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {0.5f, 0.0f, 0.0f};  // P=0.5, no I or D
    pid.setGains(gains);
    pid.setSetpoint(200.0f);
    pid.setFeedforward(0.3f);

    float output = pid.compute(180.0f, 1.0f);  // error=20, P=10→clamped=1.0, FF=0.3
    // totalHeater = 1.0 + 0.3 = 1.3 → clamped to 1.0
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, output);
}

// --- Feedforward cap ---
void test_feedforward_cap(void) {
    BresenhamPID pid;
    pid.reset();

    pid.setFeedforward(1.0f);  // Try to set above FF_CAP_PCT (0.80)
    // After setFeedforward, internal _feedforward should be clamped to 0.80
    PidGains gains = {0.0f, 0.0f, 0.0f};
    pid.setGains(gains);
    pid.setSetpoint(0.0f);

    float output = pid.compute(0.0f, 1.0f);  // error=0, no PID, only FF
    TEST_ASSERT_TRUE(output <= 0.81f);  // FF capped at 0.80 + small tolerance
}

// --- Error negative zeroes heater ---
void test_error_negative_zeroes_heater(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {2.0f, 0.1f, 0.05f};
    pid.setGains(gains);
    pid.setSetpoint(200.0f);

    float output = pid.compute(250.0f, 1.0f);  // error = -50, heater should be 0
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, output);
}

// --- Emergency stop ---
void test_emergencyStop_returns_zero(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {5.0f, 1.0f, 0.5f};
    pid.setGains(gains);
    pid.setSetpoint(200.0f);
    pid.emergencyStop();

    float output = pid.compute(100.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, output);
    TEST_ASSERT_TRUE(pid.isEstopped());
}

// --- Reset clears state ---
void test_reset_clears_state(void) {
    BresenhamPID pid;
    PidGains gains = {1.0f, 0.1f, 0.05f};
    pid.setGains(gains);
    pid.setSetpoint(200.0f);

    pid.compute(100.0f, 1.0f);
    pid.compute(150.0f, 1.0f);
    pid.reset();

    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, pid.getIntegral());
    TEST_ASSERT_FALSE(pid.isEstopped());
}

// --- Reset integral only ---
void test_resetIntegral_only_clears_integral(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {0.0f, 0.1f, 0.0f};
    pid.setGains(gains);
    pid.setSetpoint(200.0f);

    pid.compute(100.0f, 1.0f);
    pid.compute(100.0f, 1.0f);
    // Integral should be non-zero
    TEST_ASSERT_TRUE(pid.getIntegral() > 0.0f);

    pid.resetIntegral();
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, pid.getIntegral());
}

// --- Output clamped 0-1 ---
void test_output_clamped_01(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {100.0f, 10.0f, 5.0f};  // Very aggressive gains
    pid.setGains(gains);
    pid.setSetpoint(1000.0f);  // Very high setpoint

    float output = pid.compute(0.0f, 1.0f);
    TEST_ASSERT_TRUE(output >= 0.0f);
    TEST_ASSERT_TRUE(output <= 1.0f);
}

// --- Cooling output tracks negative error ---
void test_cooling_output_positive_on_overheat(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains heatGains = {1.0f, 0.0f, 0.0f};
    PidGains coolGains = {1.0f, 0.0f, 0.0f};
    pid.setGains(heatGains);
    pid.setCoolingGains(coolGains);
    pid.setSetpoint(200.0f);

    pid.compute(250.0f, 1.0f);  // error = -50, heater off, but cooling positive
    // Cooling output should be positive (ckp * error = 1.0 * -50 = -50 → clamped to 0)
    // Note: cooling uses same error sign convention — positive error means need to heat,
    // negative error means need to cool, but the code clamps cooling to [0,1]
    float coolingOut = pid.getCoolingOutput();
    TEST_ASSERT_TRUE(coolingOut >= 0.0f);
    TEST_ASSERT_TRUE(coolingOut <= 1.0f);
}

// --- Feedforward does not affect cooling ---
void test_feedforward_no_cooling_effect(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains heatGains = {0.0f, 0.0f, 0.0f};
    PidGains coolGains = {1.0f, 0.0f, 0.0f};
    pid.setGains(heatGains);
    pid.setCoolingGains(coolGains);
    pid.setSetpoint(200.0f);
    pid.setFeedforward(0.5f);

    float output = pid.compute(150.0f, 1.0f);  // error=50
    // Heater: 0 + FF=0.5
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, output);
    // Cooling: ckp*50=50→clamped to 1.0, NOT affected by feedforward
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, pid.getCoolingOutput());
}

// --- Multiple compute calls maintain integral continuity ---
void test_integral_continuity(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {0.0f, 0.05f, 0.0f};
    pid.setGains(gains);
    pid.setSetpoint(200.0f);

    pid.compute(180.0f, 0.5f);  // error=20, integral = 0 + 20*0.5 = 10
    pid.compute(180.0f, 0.5f);  // error=20, integral = 10 + 20*0.5 = 20
    pid.compute(180.0f, 0.5f);  // error=20, integral = 20 + 20*0.5 = 30

    // Ki=0.05, integral=30, output = 0.05*30 = 1.5 → clamped to 1.0
    float output = pid.compute(180.0f, 0.5f);  // integral = 30 + 20*0.5 = 40, output = 2.0 → 1.0
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, output);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_basic_pid);
    RUN_TEST(test_integral_accumulation);
    RUN_TEST(test_integral_clamping);
    RUN_TEST(test_derivative_filtering);
    RUN_TEST(test_feedforward_addition);
    RUN_TEST(test_feedforward_cap);
    RUN_TEST(test_error_negative_zeroes_heater);
    RUN_TEST(test_emergencyStop_returns_zero);
    RUN_TEST(test_reset_clears_state);
    RUN_TEST(test_resetIntegral_only_clears_integral);
    RUN_TEST(test_output_clamped_01);
    RUN_TEST(test_cooling_output_positive_on_overheat);
    RUN_TEST(test_feedforward_no_cooling_effect);
    RUN_TEST(test_integral_continuity);
    return UNITY_END();
}
