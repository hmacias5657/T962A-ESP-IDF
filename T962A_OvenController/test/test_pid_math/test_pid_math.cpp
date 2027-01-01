#include "unity.h"
#include "driver/gpio.h"
#include "BresenhamPID.h"
#include "freertos/task.h"

// The stop latch and duties are shared by all instances, so clear them before each test
void setUp(void) {
    BresenhamPID pid;
    pid.reset();
    pid.clearEmergencyStop(pid.stopCount());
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

// --- PID terms. Gains are in percent of full power ---
static BresenhamPID heatingPid(PidGains gains) {
    BresenhamPID pid;
    pid.reset();
    pid.setGains(gains);
    pid.setSetpoint(200.0f);
    return pid;
}

void test_proportional_power(void) {
    BresenhamPID pid = heatingPid({2.0f, 0.0f, 0.0f});
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.01f, pid.compute(199.5f, 1.0f));  // was full power
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.4f, pid.compute(180.0f, 1.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, pid.compute(100.0f, 1.0f));
}

void test_integral_accumulation(void) {
    BresenhamPID pid = heatingPid({0.0f, 0.1f, 0.0f});
    for (int i = 1; i <= 4; i++)
        TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.02f * i, pid.compute(180.0f, 1.0f));
    pid.compute(180.0f, 0.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.09f, pid.getIntegral());
}

void test_no_windup_at_full_power(void) {
    BresenhamPID pid = heatingPid({4.0f, 0.1f, 0.0f});
    for (int i = 0; i < 100; i++)
        pid.compute(100.0f, 2.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.getIntegral());
}

void test_integral_is_limited_and_recovers(void) {
    BresenhamPID pid = heatingPid({0.0f, 0.5f, 0.0f});
    for (int i = 0; i < 1000; i++)
        pid.compute(195.0f, 1.0f);
    TEST_ASSERT_TRUE(pid.getIntegral() <= 1.0f);
    for (int i = 0; i < 1000; i++)
        pid.compute(204.0f, 1.0f);
    TEST_ASSERT_TRUE(pid.getIntegral() >= -0.05f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.getOutput());
}

// At the setpoint the oven still needs power, so a small overshoot must not cut it to zero
void test_holding_power_continues_just_above_setpoint(void) {
    BresenhamPID pid = heatingPid({4.0f, 0.1f, 0.0f});
    for (int i = 0; i < 40; i++)
        pid.compute(190.0f, 1.0f);
    TEST_ASSERT_TRUE(pid.compute(201.0f, 1.0f) > 0.2f);
}

void test_derivative_brakes_a_fast_rise_and_is_filtered(void) {
    BresenhamPID pid = heatingPid({1.0f, 0.0f, 10.0f});
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, pid.compute(150.0f, 1.0f));  // no kick at the start
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.42f, pid.compute(152.0f, 1.0f));  // 0.48 - 0.3 * 0.2
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.438f, pid.compute(152.0f, 1.0f));  // decays
}

void test_setpoint_step_gives_no_derivative_kick_but_ramp_counts(void) {
    BresenhamPID pid = heatingPid({0.0f, 0.0f, 10.0f});
    pid.compute(200.0f, 1.0f);
    pid.setSetpoint(230.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.compute(200.0f, 1.0f));
    pid.setSetpoint(232.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.06f, pid.compute(200.0f, 1.0f));
}

// --- Feedforward addition ---
void test_feedforward_addition(void) {
    BresenhamPID pid = heatingPid({0.5f, 0.0f, 0.0f});
    pid.setFeedforward(0.3f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.4f, pid.compute(180.0f, 1.0f));  // 10% + 30%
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
    TEST_ASSERT_FLOAT_WITHIN(0.001f, FF_CAP_PCT, output);
    pid.setFeedforward(-0.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.compute(0.0f, 1.0f));
    pid.setGains({1.0f, 0.0f, 0.0f});
    pid.setSetpoint(20.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.2f, pid.compute(0.0f, 1.0f));  // not reduced either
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
    pid.clearEmergencyStop(pid.stopCount());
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
    pid.clearEmergencyStop(pid.stopCount());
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
    pid.clearEmergencyStop(pid.stopCount());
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

// --- Output clamped 0-1 ---
void test_output_clamped_01(void) {
    BresenhamPID pid;
    pid.reset();
    PidGains gains = {100.0f, 10.0f, 5.0f};  // Very aggressive gains
    pid.setGains(gains);
    pid.setSetpoint(1000.0f);  // Very high setpoint

    float output = pid.compute(0.0f, 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, output);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, BresenhamPID::getHeaterDuty());
    pid.setRawHeaterPower(1.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, pid.getOutput());
    TEST_ASSERT_EQUAL_INT(BRESENHAM_CYCLES, runPowerWindow().heater);
    pid.setRawHeaterPower(-0.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.getOutput());
    TEST_ASSERT_EQUAL_INT(0, runPowerWindow().heater);
    pid.setRawCoolingPower(1.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, pid.getCoolingOutput());
    TEST_ASSERT_EQUAL_INT(BRESENHAM_CYCLES, runPowerWindow().cooling);
    pid.setRawCoolingPower(-0.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pid.getCoolingOutput());
    TEST_ASSERT_EQUAL_INT(0, runPowerWindow().cooling);
}

// --- Cooling ---
static BresenhamPID coolingPid(float setpoint) {
    BresenhamPID pid;
    pid.reset();
    pid.setGains({10.0f, 1.0f, 0.0f});
    pid.setCoolingGains({10.0f, 5.0f, 0.0f});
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
    // Power held by the integral must not keep the heater on when the fan starts
    BresenhamPID held = heatingPid({0.0f, 1.0f, 0.0f});
    for (int i = 0; i < 20; i++)
        held.compute(195.0f, 1.0f);
    TEST_ASSERT_TRUE(held.getOutput() > 0.9f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, held.compute(210.0f, 0.1f));
    // Feedforward still works close to the setpoint
    BresenhamPID ramp = heatingPid({0.0f, 0.0f, 0.0f});
    ramp.setFeedforward(0.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, ramp.compute(201.0f, 1.0f));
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
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 45.0f, measuredHz(ZC_HALF_CYCLE_US_MAX));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 65.0f, measuredHz(ZC_HALF_CYCLE_US_MIN));
}

void test_implausible_mains_frequency_uses_default(void) {
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60.0f, measuredHz(8333));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, measuredHz(3000));   // noise
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60.0f, measuredHz(8333));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, measuredHz(20000));  // one pulse per full cycle
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60.0f, measuredHz(8333));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, measuredHz(0));      // no mains
}

// --- Pulse distribution ---
void test_pulses_are_spread_evenly_in_full_cycles(void) {
    BresenhamPID pid;
    pid.setRawHeaterPower(0.25f);
    int gap = 0, longestGap = 0, on = 0;
    for (int i = 0; i < 4 * BRESENHAM_CYCLES / 2; i++) {
        BresenhamPID::handleZeroCrossing(nullptr);
        uint32_t first = g_stubGpioLevel[PIN_SSR_GATE];
        BresenhamPID::handleZeroCrossing(nullptr);
        TEST_ASSERT_EQUAL_UINT32(first, g_stubGpioLevel[PIN_SSR_GATE]);
        on += first;
        gap = first ? 0 : gap + 1;
        longestGap = gap > longestGap ? gap : longestGap;
    }
    TEST_ASSERT_EQUAL_INT(BRESENHAM_CYCLES / 2, on);  // a quarter of all cycles
    TEST_ASSERT_EQUAL_INT(3, longestGap);
}

void test_every_power_level_is_exact_on_average(void) {
    BresenhamPID pid;
    for (int duty = 0; duty <= BRESENHAM_CYCLES; duty += 5) {
        pid.outputsOff();
        pid.setRawHeaterPower((duty + 0.5f) / BRESENHAM_CYCLES);
        int on = runPowerWindow().heater + runPowerWindow().heater;
        TEST_ASSERT_EQUAL_INT(2 * duty, on);
    }
}

void test_stop_ends_a_half_finished_mains_cycle(void) {
    BresenhamPID pid;
    pid.setRawHeaterPower(1.0f);
    BresenhamPID::handleZeroCrossing(nullptr);
    TEST_ASSERT_EQUAL_UINT32(1, g_stubGpioLevel[PIN_SSR_GATE]);
    pid.outputsOff();
    BresenhamPID::handleZeroCrossing(nullptr);
    TEST_ASSERT_EQUAL_UINT32(0, g_stubGpioLevel[PIN_SSR_GATE]);
    BresenhamPID::handleZeroCrossing(nullptr);  // keep whole cycles for the next test
    BresenhamPID::handleZeroCrossing(nullptr);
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

// --- State of the outputs ---
void test_outputs_are_off_after_power_up(void) {
    g_stubGpioLevel[PIN_SSR_GATE] = g_stubGpioLevel[PIN_COOLING_FAN_SSR] = 1;
    BresenhamPID pid;
    pid.init();
    assertOutputsStayOff();
}

void test_reported_power_follows_the_last_command(void) {
    BresenhamPID pid;
    pid.setRawHeaterPower(0.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, pid.getOutput());
    pid.setRawCoolingPower(0.7f);
    TEST_ASSERT_TRUE(pid.getOutput() == 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.7f, pid.getCoolingOutput());
    pid.setRawHeaterPower(0.5f);
    TEST_ASSERT_TRUE(pid.getCoolingOutput() == 0.0f);
    pid.reset();
    TEST_ASSERT_TRUE(pid.getOutput() == 0.0f);
    pid.setRawCoolingPower(0.7f);
    pid.reset();
    TEST_ASSERT_TRUE(pid.getCoolingOutput() == 0.0f);
}

void test_a_run_is_not_influenced_by_the_previous_one(void) {
    const PidGains gains = {1.0f, 0.1f, 10.0f};
    BresenhamPID used = heatingPid(gains);
    used.setFeedforward(0.3f);
    for (int i = 0; i < 10; i++)
        used.compute(100.0f + 9.0f * i, 1.0f);
    used.reset();
    BresenhamPID fresh = heatingPid(gains);
    for (int i = 0; i < 3; i++) {
        const float expected = fresh.compute(180.0f + i, 1.0f);
        TEST_ASSERT_FLOAT_WITHIN(0.0001f, expected, used.compute(180.0f + i, 1.0f));
    }
}

void test_heater_is_off_as_soon_as_the_fan_may_run(void) {
    BresenhamPID pid = coolingPid(200.0f);
    pid.setFeedforward(0.8f);
    TEST_ASSERT_TRUE(pid.compute(200.0f + COOLING_DEADBAND_C - 0.05f, 1.0f) > 0.0f);
    TEST_ASSERT_TRUE(pid.compute(200.0f + COOLING_DEADBAND_C + 0.05f, 1.0f) == 0.0f);
}

// --- E-STOP button: closed = low, pressed or broken wire = high ---
void test_stop_button_acts_from_its_interrupt(void) {
    BresenhamPID pid;
    pid.init();
    TEST_ASSERT_FALSE(pid.isEstopped());
    startFullPower(pid);
    g_stubGpioIsr[PIN_ESTOP](nullptr);  // interference: already closed again
    TEST_ASSERT_FALSE(pid.isEstopped());
    const uint32_t before = pid.stopCount();
    g_stubGpioLevel[PIN_ESTOP] = 1;
    g_stubGpioIsr[PIN_ESTOP](nullptr);
    TEST_ASSERT_TRUE(pid.isEstopped());
    TEST_ASSERT_EQUAL_UINT32(before + 1, pid.stopCount());
    assertOutputsStayOff();
    TEST_ASSERT_FALSE(pid.clearEmergencyStop(pid.stopCount()));  // not released
    TEST_ASSERT_TRUE(pid.isEstopped());
    g_stubGpioLevel[PIN_ESTOP] = 0;
    TEST_ASSERT_TRUE(pid.isEstopped());  // releasing it is not enough
    TEST_ASSERT_TRUE(pid.clearEmergencyStop(pid.stopCount()));
    assertOutputsStayOff();
}

void test_stop_button_pressed_at_power_up_stops(void) {
    g_stubGpioLevel[PIN_ESTOP] = 1;
    BresenhamPID pid;
    pid.init();
    TEST_ASSERT_TRUE(pid.isEstopped());
    g_stubGpioLevel[PIN_ESTOP] = 0;
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_integral_accumulation);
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
    RUN_TEST(test_output_clamped_01);
    RUN_TEST(test_reports_duty_in_use_and_mains_pulses);
    RUN_TEST(test_fan_runs_only_when_too_hot);
    RUN_TEST(test_fan_power_rises_above_the_deadband);
    RUN_TEST(test_long_heating_does_not_hold_the_fan_off);
    RUN_TEST(test_heater_and_fan_are_never_on_together);
    RUN_TEST(test_heating_or_cooling_can_be_disabled);
    RUN_TEST(test_mains_frequency_is_measured_correctly);
    RUN_TEST(test_implausible_mains_frequency_uses_default);
    RUN_TEST(test_proportional_power);
    RUN_TEST(test_no_windup_at_full_power);
    RUN_TEST(test_integral_is_limited_and_recovers);
    RUN_TEST(test_holding_power_continues_just_above_setpoint);
    RUN_TEST(test_derivative_brakes_a_fast_rise_and_is_filtered);
    RUN_TEST(test_setpoint_step_gives_no_derivative_kick_but_ramp_counts);
    RUN_TEST(test_pulses_are_spread_evenly_in_full_cycles);
    RUN_TEST(test_every_power_level_is_exact_on_average);
    RUN_TEST(test_stop_ends_a_half_finished_mains_cycle);
    RUN_TEST(test_outputs_are_off_after_power_up);
    RUN_TEST(test_reported_power_follows_the_last_command);
    RUN_TEST(test_a_run_is_not_influenced_by_the_previous_one);
    RUN_TEST(test_heater_is_off_as_soon_as_the_fan_may_run);
    RUN_TEST(test_stop_button_acts_from_its_interrupt);
    RUN_TEST(test_stop_button_pressed_at_power_up_stops);
    return UNITY_END();
}
