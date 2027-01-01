#include "unity.h"
#include "ProfileEngine.h"
#include <cmath>
#include <cstring>

static ReflowRecipe makeTestRecipe() {
    ReflowRecipe r = {};
    strcpy(r.name, "TestProfile");
    r.preheatTemp = 150.0f;
    r.soakTemp = 180.0f;
    r.peakTemp = 235.0f;
    r.rampTimeSec = 60;
    r.soakTimeSec = 90;
    r.reflowTimeSec = 30;
    r.holdTimeSec = 15;
    return r;
}

void setUp(void) {}
void tearDown(void) {}

// --- Unloaded state ---
void test_unloaded_returns_zero(void) {
    ProfileEngine pe;
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, pe.getSetpoint(0));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, pe.getSetpoint(100));
    TEST_ASSERT_EQUAL_INT(STAGE_IDLE, pe.getStage(0));
    TEST_ASSERT_EQUAL_UINT32(0, pe.getTotalDuration());
    TEST_ASSERT_NULL(pe.getRecipe());
}

// --- Ramp stage interpolation ---
void test_ramp_interpolation_start(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    // At t=0: setpoint should be AMBIENT_TEMP (25.0)
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, pe.getSetpoint(0));
}

void test_ramp_interpolation_mid(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    // At t=30 (mid of 60s ramp): halfway between 25 and preheat temperature
    float expected = 25.0f + 0.5f * (150.0f - 25.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, expected, pe.getSetpoint(30));
}

void test_ramp_interpolation_end(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    // At t=60 (end of ramp): should be preheatTemp
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 150.0f, pe.getSetpoint(60));
}

// --- Soak stage ---
void test_soak_rises_from_preheat_to_soak(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 150.0f, pe.getSetpoint(61));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 165.0f, pe.getSetpoint(105));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 180.0f, pe.getSetpoint(150));
}

void test_preheat_above_soak_is_limited_to_soak(void) {
    ReflowRecipe r = makeTestRecipe();
    r.preheatTemp = 200.0f;
    ProfileEngine pe;
    pe.loadRecipe(r);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 180.0f, pe.getSetpoint(60));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 180.0f, pe.getSetpoint(100));
}

// The setpoint never jumps, also not without a soak stage
void test_setpoint_is_continuous(void) {
    ReflowRecipe r = makeTestRecipe();
    for (int soak = 0; soak <= 90; soak += 45) {
        r.soakTimeSec = (uint16_t)soak;
        ProfileEngine pe;
        pe.loadRecipe(r);
        for (uint32_t t = 0; t < pe.getTotalDuration(); t++)
            TEST_ASSERT_TRUE(fabsf(pe.getSetpoint(t + 1) - pe.getSetpoint(t)) < 4.0f);
    }
}

// --- Reflow stage interpolation ---
void test_reflow_interpolation(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    // Reflow: t=151 to t=180, interpolate from 180 to 235
    // At t=165 (mid): 180 + 0.5*(235-180) = 207.5
    uint32_t midReflow = 60 + 90 + 15;  // 165
    float expected = 180.0f + 0.5f * (235.0f - 180.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, expected, pe.getSetpoint(midReflow));
}

// --- Hold stage ---
void test_hold_constant(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    // Hold: t=181 to t=195, constant at peakTemp
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 235.0f, pe.getSetpoint(181));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 235.0f, pe.getSetpoint(190));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 235.0f, pe.getSetpoint(195));
}

// --- Cooldown stage ---
void test_cooldown_decay(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    // Cooldown starts at t=195 (holdEnd), ends at t=255 (195+60)
    // Midpoint of cooldown is t=225
    // At t=225 (mid): interpolate from 235 to 25
    float expected = 235.0f + 0.5f * (25.0f - 235.0f);  // = 130.0
    TEST_ASSERT_FLOAT_WITHIN(0.1f, expected, pe.getSetpoint(225));
}

// --- Complete stage ---
void test_complete_returns_ambient(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    uint32_t total = pe.getTotalDuration();
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, pe.getSetpoint(total + 1));
}

// --- Stage transitions ---
void test_stage_transitions(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    // Boundary checks — getStage uses strict < comparisons
    TEST_ASSERT_EQUAL_INT(STAGE_PREHEAT, pe.getStage(0));
    TEST_ASSERT_EQUAL_INT(STAGE_PREHEAT, pe.getStage(59));
    TEST_ASSERT_EQUAL_INT(STAGE_SOAK, pe.getStage(60));
    TEST_ASSERT_EQUAL_INT(STAGE_SOAK, pe.getStage(149));
    TEST_ASSERT_EQUAL_INT(STAGE_REFLOW, pe.getStage(150));
    TEST_ASSERT_EQUAL_INT(STAGE_REFLOW, pe.getStage(179));
    TEST_ASSERT_EQUAL_INT(STAGE_HOLD, pe.getStage(180));
    TEST_ASSERT_EQUAL_INT(STAGE_HOLD, pe.getStage(194));
    TEST_ASSERT_EQUAL_INT(STAGE_COOLDOWN, pe.getStage(195));
    TEST_ASSERT_EQUAL_INT(STAGE_COOLDOWN, pe.getStage(254));
    TEST_ASSERT_EQUAL_INT(STAGE_COMPLETE, pe.getStage(255));
}

// --- Ramp rate ---
void test_ramp_rate_preheat(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    float rate = pe.getRampRate(30);  // During preheat
    float expected = (150.0f - 25.0f) / 60.0f;
    TEST_ASSERT_FLOAT_WITHIN(0.01f, expected, rate);
}

void test_ramp_rate_soak(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 30.0f / 90.0f, pe.getRampRate(100));
}

void test_ramp_rate_reflow(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    float rate = pe.getRampRate(165);  // During reflow
    float expected = (235.0f - 180.0f) / 30.0f;
    TEST_ASSERT_FLOAT_WITHIN(0.01f, expected, rate);
}

void test_ramp_rate_cooldown(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -1.0f, pe.getRampRate(225));  // Cooldown: -1
}

// --- Total duration ---
void test_total_duration(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    // 60 + 90 + 30 + 15 + 60 (cooldown) = 255
    TEST_ASSERT_EQUAL_UINT32(255, pe.getTotalDuration());
}

// --- Edge cases ---
void test_zero_ramp_time(void) {
    ReflowRecipe r = makeTestRecipe();
    r.rampTimeSec = 0;
    ProfileEngine pe;
    pe.loadRecipe(r);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 150.0f, pe.getSetpoint(0));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 165.0f, pe.getSetpoint(45));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.33f, pe.getRampRate(0));  // that of the soak stage
    TEST_ASSERT_EQUAL_INT(STAGE_SOAK, pe.getStage(1));
}

void test_zero_reflow_time(void) {
    ReflowRecipe r = makeTestRecipe();
    r.reflowTimeSec = 0;
    ProfileEngine pe;
    pe.loadRecipe(r);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 180.0f, pe.getSetpoint(150));
    TEST_ASSERT_EQUAL_INT(STAGE_HOLD, pe.getStage(151));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 235.0f, pe.getSetpoint(151));
    TEST_ASSERT_EQUAL_INT(STAGE_COMPLETE, pe.getStage(300));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, pe.getSetpoint(300));
}

// --- Cooldown continues while hot ---
void test_cooldown_continues_until_cool_or_time_limit(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    uint32_t end = pe.getTotalDuration();
    TEST_ASSERT_EQUAL_INT(STAGE_COOLDOWN, pe.getStage(end, COOLDOWN_END_C + 1.0f));
    TEST_ASSERT_EQUAL_INT(STAGE_COMPLETE, pe.getStage(end, COOLDOWN_END_C - 1.0f));
    TEST_ASSERT_EQUAL_INT(STAGE_COMPLETE,
                          pe.getStage(end + COOLDOWN_EXTRA_MAX_SEC, COOLDOWN_END_C + 1.0f));
    // A cool oven does not end the profile early
    TEST_ASSERT_EQUAL_INT(STAGE_HOLD, pe.getStage(185, 50.0f));
    TEST_ASSERT_EQUAL_INT(STAGE_COOLDOWN, pe.getStage(200, 50.0f));
}

// --- Run clock ---
// Advances the clock in control steps, with the oven at a fixed distance from the setpoint
static void follow(ProfileEngine& pe, int64_t& now, float seconds, float lag) {
    for (float t = 0.0f; t < seconds; t += 2.0f) {
        now += 2000000;
        pe.update(now, pe.getSetpoint(pe.elapsedSec()) - lag);
    }
}

void test_every_run_starts_at_zero(void) {
    ProfileEngine pe;
    int64_t now = 5000000;
    pe.loadRecipe(makeTestRecipe());
    pe.start(now, 300);
    TEST_ASSERT_EQUAL_UINT32(0, pe.elapsedSec());
    follow(pe, now, 100.0f, 0.0f);
    TEST_ASSERT_EQUAL_UINT32(100, pe.elapsedSec());
    now = 400000000;
    pe.start(now, 300);
    TEST_ASSERT_EQUAL_UINT32(0, pe.elapsedSec());
    TEST_ASSERT_EQUAL_INT(STAGE_PREHEAT, pe.currentStage(25.0f));
}

void test_run_clock_does_not_drift(void) {
    ReflowRecipe r = makeTestRecipe();
    r.rampTimeSec = 5000;
    ProfileEngine pe;
    pe.loadRecipe(r);
    pe.start(0, 300);
    for (int i = 1; i <= 1000; i++)
        pe.update((int64_t)i * 2560000, 200.0f);  // control interval at 50 Hz
    TEST_ASSERT_EQUAL_UINT32(2560, pe.elapsedSec());
}

void test_clock_waits_for_a_slow_oven(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    int64_t now = 0;
    pe.start(now, 300);
    follow(pe, now, 40.0f, PROFILE_MAX_LAG_C - 1.0f);  // a normal lag does not pause
    TEST_ASSERT_EQUAL_UINT32(40, pe.elapsedSec());
    TEST_ASSERT_FALSE(pe.isWaiting());
    follow(pe, now, 60.0f, PROFILE_MAX_LAG_C + 1.0f);
    TEST_ASSERT_EQUAL_UINT32(40, pe.elapsedSec());
    TEST_ASSERT_TRUE(pe.isWaiting());
    follow(pe, now, 10.0f, 0.0f);
    TEST_ASSERT_EQUAL_UINT32(50, pe.elapsedSec());
    TEST_ASSERT_FALSE(pe.isWaiting());
}

void test_waiting_too_long_is_reported(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    int64_t now = 0;
    pe.start(now, 300);
    follow(pe, now, 40.0f, 0.0f);
    follow(pe, now, 300.0f, 50.0f);
    TEST_ASSERT_FALSE(pe.waitedTooLong());
    follow(pe, now, 2.0f, 50.0f);
    TEST_ASSERT_TRUE(pe.waitedTooLong());
    pe.start(now, 300);
    TEST_ASSERT_FALSE(pe.waitedTooLong());
}

void test_hold_starts_only_at_peak_temperature(void) {
    for (int hold = 0; hold <= 15; hold += 15) {  // also without a hold stage
        ReflowRecipe r = makeTestRecipe();
        r.holdTimeSec = (uint16_t)hold;
        ProfileEngine pe;
        pe.loadRecipe(r);
        int64_t now = 0;
        pe.start(now, 300);
        follow(pe, now, 200.0f, PEAK_REACHED_C + 1.0f);
        TEST_ASSERT_TRUE(pe.isWaiting());
        TEST_ASSERT_EQUAL_INT(STAGE_REFLOW, pe.currentStage(231.0f));
        TEST_ASSERT_FLOAT_WITHIN(0.01f, 235.0f, pe.getSetpoint(pe.elapsedSec()));
        follow(pe, now, 4.0f, PEAK_REACHED_C - 1.0f);
        TEST_ASSERT_EQUAL_INT(hold > 0 ? STAGE_HOLD : STAGE_COOLDOWN, pe.currentStage(233.0f));
    }
}

void test_cooldown_never_waits(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    int64_t now = 0;
    pe.start(now, 300);
    follow(pe, now, 200.0f, 0.0f);
    follow(pe, now, 30.0f, 100.0f);
    TEST_ASSERT_EQUAL_UINT32(230, pe.elapsedSec());
}

void test_bake_time_starts_when_the_oven_is_hot(void) {
    ReflowRecipe r = makeTestRecipe();
    r.rampTimeSec = r.soakTimeSec = r.holdTimeSec = 0;
    r.reflowTimeSec = 60;
    r.soakTemp = r.peakTemp = 110.0f;
    ProfileEngine pe;
    pe.loadRecipe(r);
    int64_t now = 0;
    pe.start(now, 1200);
    follow(pe, now, 200.0f, 80.0f);
    TEST_ASSERT_EQUAL_UINT32(0, pe.elapsedSec());
    follow(pe, now, 62.0f, 5.0f);  // ends although it is a little below the target
    TEST_ASSERT_EQUAL_INT(STAGE_COOLDOWN, pe.currentStage(105.0f));
}

void test_abort_goes_to_cooldown_and_never_heats_again(void) {
    for (int hold = 0; hold <= 15; hold += 15) {
        ReflowRecipe r = makeTestRecipe();
        r.holdTimeSec = (uint16_t)hold;
        ProfileEngine pe;
        pe.loadRecipe(r);
        int64_t now = 0;
        pe.start(now, 300);
        follow(pe, now, 60.0f, 0.0f);
        pe.abort();
        TEST_ASSERT_TRUE(pe.wasAborted());
        for (int i = 0; i < 20; i++) {
            now += 2000000;
            pe.update(now, 150.0f);
            TEST_ASSERT_EQUAL_INT(STAGE_COOLDOWN, pe.currentStage(150.0f));
            TEST_ASSERT_FLOAT_WITHIN(0.01f, 25.0f, pe.getSetpoint(pe.elapsedSec()));
        }
        TEST_ASSERT_EQUAL_INT(STAGE_COMPLETE, pe.currentStage(COOLDOWN_END_C - 1.0f));
        pe.start(now, 300);
        TEST_ASSERT_FALSE(pe.wasAborted());
        TEST_ASSERT_EQUAL_INT(STAGE_PREHEAT, pe.currentStage(25.0f));
    }
}

void test_abort_during_a_wait_ends_the_wait(void) {
    ProfileEngine pe;
    pe.loadRecipe(makeTestRecipe());
    int64_t now = 0;
    pe.start(now, 300);
    follow(pe, now, 200.0f, 5.0f);
    TEST_ASSERT_TRUE(pe.isWaiting());
    pe.abort();
    now += 2000000;
    pe.update(now, 200.0f);
    TEST_ASSERT_FALSE(pe.isWaiting());
    TEST_ASSERT_EQUAL_INT(STAGE_COOLDOWN, pe.currentStage(200.0f));
}

void test_bake_starts_at_its_target(void) {
    ReflowRecipe r = makeTestRecipe();
    r.rampTimeSec = 0;
    r.soakTimeSec = 0;
    r.soakTemp = r.peakTemp = 110.0f;
    ProfileEngine pe;
    pe.loadRecipe(r);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 110.0f, pe.getSetpoint(0));
    TEST_ASSERT_EQUAL_INT(STAGE_REFLOW, pe.getStage(0));
}

// --- Setpoint limits ---
void test_setpoint_never_exceeds_limit(void) {
    ReflowRecipe r = makeTestRecipe();
    r.preheatTemp = MAX_SETPOINT_C + 40.0f;
    r.soakTemp = MAX_SETPOINT_C + 30.0f;
    r.peakTemp = MAX_SETPOINT_C + 1.0f;
    ProfileEngine pe;
    pe.loadRecipe(r);
    for (uint32_t t = 0; t <= pe.getTotalDuration() + 10; t++)
        TEST_ASSERT_TRUE(pe.getSetpoint(t) <= MAX_SETPOINT_C);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, MAX_SETPOINT_C, pe.getRecipe()->preheatTemp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, MAX_SETPOINT_C, pe.getRecipe()->soakTemp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, MAX_SETPOINT_C, pe.getRecipe()->peakTemp);
}

void test_corrupt_temperatures_become_minimum(void) {
    ReflowRecipe r = makeTestRecipe();
    r.soakTemp = NAN;
    r.peakTemp = -1000.0f;
    clampRecipeTemps(r);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, MIN_SETPOINT_C, r.soakTemp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, MIN_SETPOINT_C, r.peakTemp);
}

void test_normal_temperatures_unchanged(void) {
    ReflowRecipe r = makeTestRecipe();
    clampRecipeTemps(r);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 150.0f, r.preheatTemp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 180.0f, r.soakTemp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 235.0f, r.peakTemp);
}

void test_limit_keeps_margin_below_trip_point(void) {
    TEST_ASSERT_TRUE(MAX_SETPOINT_C + 15.0f <= OVERTEMP_C);
    TEST_ASSERT_TRUE(MAX_SETPOINT_C < OVERTEMP_RELEASE_C);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_unloaded_returns_zero);
    RUN_TEST(test_ramp_interpolation_start);
    RUN_TEST(test_ramp_interpolation_mid);
    RUN_TEST(test_ramp_interpolation_end);
    RUN_TEST(test_reflow_interpolation);
    RUN_TEST(test_hold_constant);
    RUN_TEST(test_cooldown_decay);
    RUN_TEST(test_complete_returns_ambient);
    RUN_TEST(test_stage_transitions);
    RUN_TEST(test_ramp_rate_preheat);
    RUN_TEST(test_ramp_rate_soak);
    RUN_TEST(test_ramp_rate_reflow);
    RUN_TEST(test_ramp_rate_cooldown);
    RUN_TEST(test_total_duration);
    RUN_TEST(test_zero_ramp_time);
    RUN_TEST(test_zero_reflow_time);
    RUN_TEST(test_setpoint_never_exceeds_limit);
    RUN_TEST(test_corrupt_temperatures_become_minimum);
    RUN_TEST(test_normal_temperatures_unchanged);
    RUN_TEST(test_limit_keeps_margin_below_trip_point);
    RUN_TEST(test_cooldown_continues_until_cool_or_time_limit);
    RUN_TEST(test_every_run_starts_at_zero);
    RUN_TEST(test_run_clock_does_not_drift);
    RUN_TEST(test_bake_starts_at_its_target);
    RUN_TEST(test_soak_rises_from_preheat_to_soak);
    RUN_TEST(test_preheat_above_soak_is_limited_to_soak);
    RUN_TEST(test_setpoint_is_continuous);
    RUN_TEST(test_clock_waits_for_a_slow_oven);
    RUN_TEST(test_waiting_too_long_is_reported);
    RUN_TEST(test_hold_starts_only_at_peak_temperature);
    RUN_TEST(test_cooldown_never_waits);
    RUN_TEST(test_bake_time_starts_when_the_oven_is_hot);
    RUN_TEST(test_abort_goes_to_cooldown_and_never_heats_again);
    RUN_TEST(test_abort_during_a_wait_ends_the_wait);
    return UNITY_END();
}
