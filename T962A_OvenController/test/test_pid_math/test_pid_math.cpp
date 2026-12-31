#include "unity.h"
#include "driver/gpio.h"
#include "BresenhamPID.h"
#include "freertos/task.h"

// The stop latch and duties are shared by all instances, so clear them before each test
void setUp(void) {
    BresenhamPID pid;
    pid.reset();
    pid.clearEmergencyStop();
}

struct OnCounts {
    int heater;
    int cooling;
};

// Runs one full power window and counts the half-cycles with each output on
static OnCounts runPowerWindow(void) {
    OnCounts n = {0, 0};
    for (int i = 0; i < BRESENHAM_CYCLES; i++) {
        BresenhamPID::handleZeroCrossing(nullptr);
        n.heater += g_stubGpioLevel[PIN_SSR_GATE];
        n.cooling += g_stubGpioLevel[PIN_COOLING_FAN_SSR];
    }
    return n;
}

static void assertOutputsStayOff(void) {
    TEST_ASSERT_EQUAL_UINT32(0, g_stubGpioLevel[PIN_SSR_GATE]);
    TEST_ASSERT_EQUAL_UINT32(0, g_stubGpioLevel[PIN_COOLING_FAN_SSR]);
    OnCounts n = runPowerWindow();
    TEST_ASSERT_EQUAL_INT(0, n.heater);
    TEST_ASSERT_EQUAL_INT(0, n.cooling);
}

// Full heater duty, set through the normal control path
static void startFullPower(BresenhamPID& pid) {
    pid.setGains({1.0f, 0.0f, 0.0f});
    pid.setCoolingGains({0.0f, 0.0f, 0.0f});
    pid.setSetpoint(200.0f);
    pid.compute(100.0f, 1.0f);
    TEST_ASSERT_EQUAL_INT(BRESENHAM_CYCLES, runPowerWindow().heater);
}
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

void test_estop_keeps_heater_off_across_zero_crossings(void) {
    BresenhamPID pid;
    startFullPower(pid);
    pid.emergencyStop();
    assertOutputsStayOff();
}

void test_estop_keeps_fan_off_across_zero_crossings(void) {
    BresenhamPID pid;
    pid.setRawCoolingPower(1.0f);
    TEST_ASSERT_EQUAL_INT(BRESENHAM_CYCLES, runPowerWindow().cooling);
    pid.emergencyStop();
    assertOutputsStayOff();
}

void test_estop_acknowledge_leaves_outputs_off(void) {
    BresenhamPID pid;
    startFullPower(pid);
    pid.emergencyStop();
    pid.reset();
    pid.clearEmergencyStop();
    TEST_ASSERT_FALSE(pid.isEstopped());
    assertOutputsStayOff();
}

void test_estop_blocks_all_output_writes(void) {
    BresenhamPID pid;
    pid.emergencyStop();
    pid.setRawHeaterPower(1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.getOutput());
    assertOutputsStayOff();
    pid.setRawCoolingPower(1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.getCoolingOutput());
    assertOutputsStayOff();
    pid.setSetpoint(200.0f);
    pid.setGains({1.0f, 0.0f, 0.0f});
    pid.compute(100.0f, 1.0f);
    // Writes refused during the stop must not take effect after it is acknowledged
    pid.clearEmergencyStop();
    assertOutputsStayOff();
}

void test_reset_does_not_release_estop(void) {
    BresenhamPID pid;
    pid.emergencyStop();
    pid.reset();
    TEST_ASSERT_TRUE(pid.isEstopped());
    pid.setRawHeaterPower(1.0f);
    assertOutputsStayOff();
}

void test_reset_and_outputsOff_stop_power(void) {
    BresenhamPID pid;
    startFullPower(pid);
    pid.reset();
    assertOutputsStayOff();
    startFullPower(pid);
    pid.outputsOff();
    assertOutputsStayOff();
}

void test_heater_works_again_after_acknowledge(void) {
    BresenhamPID pid;
    pid.emergencyStop();
    pid.clearEmergencyStop();
    pid.setRawHeaterPower(0.5f);
    TEST_ASSERT_EQUAL_INT(BRESENHAM_CYCLES / 2, runPowerWindow().heater);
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

// --- Cooling ---
static BresenhamPID coolingPid(float setpoint) {
    BresenhamPID pid;
    pid.reset();
    pid.setGains({0.1f, 0.01f, 0.0f});
    pid.setCoolingGains({0.1f, 0.05f, 0.0f});
    pid.setSetpoint(setpoint);
    return pid;
}

void test_fan_runs_only_when_too_hot(void) {
    BresenhamPID pid = coolingPid(200.0f);
    pid.compute(100.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.getCoolingOutput());
    pid.compute(250.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, pid.getCoolingOutput());
    TEST_ASSERT_EQUAL_INT(BRESENHAM_CYCLES, runPowerWindow().cooling);
    TEST_ASSERT_EQUAL_INT(0, runPowerWindow().heater);
}

void test_fan_power_rises_above_the_deadband(void) {
    BresenhamPID pid = coolingPid(200.0f);
    pid.compute(200.0f + COOLING_DEADBAND_C - 1.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.getCoolingOutput());
    pid.compute(200.0f + COOLING_DEADBAND_C + 5.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, pid.getCoolingOutput());
}

void test_long_heating_does_not_hold_the_fan_off(void) {
    BresenhamPID pid = coolingPid(200.0f);
    for (int i = 0; i < 50; i++)
        pid.compute(100.0f, 2.0f);
    pid.compute(250.0f, 0.1f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, pid.getCoolingOutput());
}

void test_heater_and_fan_are_never_on_together(void) {
    BresenhamPID pid = coolingPid(200.0f);
    pid.setFeedforward(0.5f);
    for (float temp = 150.0f; temp <= 250.0f; temp += 0.5f) {
        float heater = pid.compute(temp, 1.0f);
        TEST_ASSERT_TRUE(heater == 0.0f || pid.getCoolingOutput() == 0.0f);
    }
    // Feedforward still works close to the setpoint
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, pid.compute(201.0f, 1.0f));
}

void test_heating_or_cooling_can_be_disabled(void) {
    BresenhamPID pid = coolingPid(200.0f);
    pid.setFeedforward(0.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.compute(100.0f, 1.0f, false, true));
    TEST_ASSERT_EQUAL_INT(0, runPowerWindow().heater);
    pid.compute(250.0f, 1.0f, false, true);  // cooldown
    TEST_ASSERT_EQUAL_INT(BRESENHAM_CYCLES, runPowerWindow().cooling);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.compute(250.0f, 1.0f, true, false));
    TEST_ASSERT_EQUAL_INT(0, runPowerWindow().cooling);
}

// --- Mains frequency ---
static int64_t s_halfCycleUs;
static void mainsPulse(void) {
    g_stubTimeUs += s_halfCycleUs;
    BresenhamPID::handleZeroCrossing(nullptr);
}
static float measuredHz(int64_t halfCycleUs) {
    s_halfCycleUs = halfCycleUs;
    g_stubDelayHook = halfCycleUs > 0 ? mainsPulse : nullptr;
    BresenhamPID::measureLineFrequency();
    g_stubDelayHook = nullptr;
    return BresenhamPID::getLineFrequency();
}

void test_mains_frequency_is_measured_correctly(void) {
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, measuredHz(10000));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60.0f, measuredHz(8333));
}

void test_implausible_mains_frequency_uses_default(void) {
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60.0f, measuredHz(8333));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, measuredHz(3000));   // noise
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60.0f, measuredHz(8333));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, measuredHz(20000));  // one pulse per full cycle
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60.0f, measuredHz(8333));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, measuredHz(0));      // no mains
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

// --- Values used by the safety checks ---
void test_reports_duty_in_use_and_mains_pulses(void) {
    BresenhamPID pid;
    uint32_t before = BresenhamPID::getZeroCrossCount();
    startFullPower(pid);  // runs one power window
    TEST_ASSERT_EQUAL_UINT32(BRESENHAM_CYCLES, BresenhamPID::getZeroCrossCount() - before);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, BresenhamPID::getHeaterDuty());
    pid.emergencyStop();
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, BresenhamPID::getHeaterDuty());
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
    RUN_TEST(test_estop_keeps_heater_off_across_zero_crossings);
    RUN_TEST(test_estop_keeps_fan_off_across_zero_crossings);
    RUN_TEST(test_estop_acknowledge_leaves_outputs_off);
    RUN_TEST(test_estop_blocks_all_output_writes);
    RUN_TEST(test_reset_does_not_release_estop);
    RUN_TEST(test_reset_and_outputsOff_stop_power);
    RUN_TEST(test_heater_works_again_after_acknowledge);
    RUN_TEST(test_reset_clears_state);
    RUN_TEST(test_resetIntegral_only_clears_integral);
    RUN_TEST(test_output_clamped_01);
    RUN_TEST(test_integral_continuity);
    RUN_TEST(test_reports_duty_in_use_and_mains_pulses);
    RUN_TEST(test_fan_runs_only_when_too_hot);
    RUN_TEST(test_fan_power_rises_above_the_deadband);
    RUN_TEST(test_long_heating_does_not_hold_the_fan_off);
    RUN_TEST(test_heater_and_fan_are_never_on_together);
    RUN_TEST(test_heating_or_cooling_can_be_disabled);
    RUN_TEST(test_mains_frequency_is_measured_correctly);
    RUN_TEST(test_implausible_mains_frequency_uses_default);
    return UNITY_END();
}
