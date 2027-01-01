// Sends commands to the control task and checks the status that it reports
#include "Rig.h"

static OvenCommand startCommand(OvenCommandType type, float peakTemp) {
    storeRecipe();
    OvenData d = {};
    loadData(d);
    OvenCommand c = {};
    c.type = type;
    c.recipe = d.recipes[0];
    c.recipe.peakTemp = peakTemp;
    c.recipeIndex = 3;
    return c;
}

static void waitUntilIdle(Rig& rig) {
    for (int s = 0; s < 2000 && rig.published.state != OVEN_IDLE; s++)
        rig.run(1);
    TEST_ASSERT_EQUAL_INT(OVEN_IDLE, rig.published.state);
}

void test_status_describes_the_run(void) {
    Rig rig;
    rig.run(1);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, rig.published.temps.avg);
    rig.send(startCommand(CMD_START_REFLOW, 220.0f));
    rig.run(60);
    const ThermalTelemetry& t = rig.published.telemetry;
    TEST_ASSERT_EQUAL_INT(1, rig.filterResets);
    TEST_ASSERT_FLOAT_WITHIN(3.0f, rig.oven.sensor(), rig.published.temps.avg);
    TEST_ASSERT_TRUE(t.actualTemp > 30.0f && t.actualTemp == t.temps.avg);
    TEST_ASSERT_TRUE(t.heaterPower > 0.1f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, BresenhamPID::getHeaterDuty(), t.heaterPower);
    TEST_ASSERT_TRUE(t.coolingPower == 0.0f);
    bool fanUsed = false;
    for (int s = 0; s < 1000 && rig.published.state != OVEN_IDLE; s++) {
        rig.run(1);
        if (t.stage == STAGE_COOLDOWN) {
            TEST_ASSERT_TRUE(t.heaterPower == 0.0f);
            fanUsed = fanUsed || t.coolingPower > 0.5f;
        }
    }
    TEST_ASSERT_TRUE(fanUsed);
    TEST_ASSERT_EQUAL_INT(STAGE_COMPLETE, t.stage);
    TEST_ASSERT_TRUE(t.heaterPower == 0.0f && t.coolingPower == 0.0f);
    TEST_ASSERT_EQUAL_UINT32(1, rig.published.result.count);
    TEST_ASSERT_EQUAL_INT(3, rig.published.result.recipeIndex);
    TEST_ASSERT_FALSE(rig.published.result.calibration);
}

void test_samples_add_up_to_the_control_interval(void) {
    Rig rig;
    rig.run(1);
    rig.control.handle(startCommand(CMD_START_REFLOW, 220.0f), g_stubTimeUs);
    for (int interval = 0; interval < 3; interval++) {
        const uint32_t steps = rig.control.status().controlSteps;
        uint32_t total = 0;
        for (int i = 0; i < SAMPLES_PER_PID_INTERVAL; i++) {
            const uint32_t period = rig.control.samplePeriodMs();
            TEST_ASSERT_UINT32_WITHIN(1, rig.pid.getPidIntervalMs() / SAMPLES_PER_PID_INTERVAL,
                                      period);
            total += period;
            rig.control.sample(g_stubTimeUs);
        }
        TEST_ASSERT_EQUAL_UINT32(rig.pid.getPidIntervalMs(), total);
        TEST_ASSERT_EQUAL_UINT32(steps + 1, rig.control.status().controlSteps);
    }
}

void test_warm_oven_is_not_cooled_at_the_start(void) {
    Rig rig(90.0f);
    rig.run(1);
    rig.send(startCommand(CMD_START_REFLOW, 220.0f));
    for (int s = 0; s < 20; s++) {
        rig.run(1);
        TEST_ASSERT_EQUAL_INT(OVEN_REFLOW, rig.published.state);
        TEST_ASSERT_TRUE(rig.published.telemetry.coolingPower == 0.0f);
    }
}

void test_calibration_adds_power_on_the_ramp(void) {
    float power[2];
    for (int i = 0; i < 2; i++) {
        Rig rig;
        rig.run(1);
        OvenCommand c = startCommand(CMD_START_REFLOW, 220.0f);
        if (i == 1)
            c.calib.heatRate[0] = 1.5f;
        rig.send(c);
        rig.run(10);
        power[i] = rig.published.telemetry.heaterPower;
    }
    // 0.83 °C/s of the possible 1.5 °C/s
    TEST_ASSERT_TRUE(power[1] - power[0] > 0.2f);
}

void test_only_recipes_with_fine_tuning_are_tuned(void) {
    for (int fineTune = 0; fineTune < 2; fineTune++) {
        Rig rig;
        rig.run(1);
        OvenCommand c = startCommand(CMD_START_REFLOW, 220.0f);
        c.recipe.fineTuneEnabled = fineTune != 0;
        for (int z = 0; z < PID_ZONES; z++)
            c.recipe.heaterGains[z] = {1.5f, 0.15f, 0.0f};  // overshoots
        rig.send(c);
        rig.run(1);
        waitUntilIdle(rig);
        const OvenResult& r = rig.published.result;
        TEST_ASSERT_EQUAL(fineTune != 0, r.tuned);
        const bool changed =
            memcmp(r.heaterGains, c.recipe.heaterGains, sizeof(r.heaterGains)) != 0;
        TEST_ASSERT_EQUAL(fineTune != 0, changed);
        // Cooldown says nothing about the heater
        TEST_ASSERT_TRUE(r.heaterGains[3].kp == 1.5f);
    }
}

void test_oven_that_is_too_weak_stops(void) {
    OvenModel weak;
    weak.maxTemp = 215.0f;
    Rig reflow(25.0f, weak);
    reflow.run(1);
    reflow.send(startCommand(CMD_START_REFLOW, 260.0f));
    reflow.run(1100);
    TEST_ASSERT_EQUAL_INT(OVEN_STOPPED, reflow.published.state);
    TEST_ASSERT_EQUAL_INT(STOP_TOO_SLOW, reflow.published.stopReason);
    TEST_ASSERT_TRUE(reflow.outputsOff());
    // A bake may take longer to heat up
    Rig bake(25.0f, weak);
    bake.run(1);
    OvenCommand c = startCommand(CMD_START_BAKE, 250.0f);
    c.recipe.preheatTemp = c.recipe.soakTemp = 250.0f;
    c.recipe.rampTimeSec = 0;
    bake.send(c);
    bake.run(1000);
    TEST_ASSERT_EQUAL_INT(OVEN_BAKE, bake.published.state);
    TEST_ASSERT_TRUE(bake.published.telemetry.waiting);
    bake.run(300);
    TEST_ASSERT_EQUAL_INT(STOP_TOO_SLOW, bake.published.stopReason);
}

void test_status_describes_the_calibration(void) {
    Rig rig;
    rig.run(1);
    rig.send(startCommand(CMD_START_CALIBRATION, 900.0f));
    OvenCommand finish = {};
    finish.type = CMD_FINISH;  // is for runs only
    rig.send(finish);
    rig.run(30);
    const OvenStatus& s = rig.published;
    TEST_ASSERT_EQUAL_INT(OVEN_CALIBRATION, s.state);
    TEST_ASSERT_FALSE(s.finishing);
    TEST_ASSERT_FALSE(s.calibCooling);
    TEST_ASSERT_EQUAL_INT(STAGE_PREHEAT, s.telemetry.stage);
    TEST_ASSERT_UINT32_WITHIN(3, 28, s.telemetry.elapsedSec);
    TEST_ASSERT_TRUE(s.telemetry.setpoint == MAX_SETPOINT_C);
    TEST_ASSERT_TRUE(s.telemetry.heaterPower == 1.0f && s.telemetry.coolingPower == 0.0f);
    TEST_ASSERT_TRUE(s.telemetry.actualTemp == s.telemetry.temps.avg);
    TEST_ASSERT_TRUE(s.calibRate > 0.5f && s.calibData.heatRate[0] > 0.5f);
    for (int i = 0; i < 600 && !s.calibCooling; i++)
        rig.run(1);
    rig.run(3);
    TEST_ASSERT_TRUE(s.calibBand >= PID_ZONES - 2);
    TEST_ASSERT_EQUAL_INT(STAGE_COOLDOWN, s.telemetry.stage);
    TEST_ASSERT_TRUE(s.telemetry.heaterPower == 0.0f && s.telemetry.coolingPower == 1.0f);
    waitUntilIdle(rig);
    TEST_ASSERT_EQUAL_INT(STAGE_COMPLETE, s.telemetry.stage);
    TEST_ASSERT_TRUE(s.result.calibration);
    TEST_ASSERT_FALSE(s.result.tuned);
    TEST_ASSERT_TRUE(s.result.calib.coolRate[3] > 0.5f);
    TEST_ASSERT_EQUAL_INT(3, s.result.recipeIndex);
    // The result of a run that follows is not taken for a calibration
    OvenCommand run = startCommand(CMD_START_REFLOW, 220.0f);
    run.recipeIndex = 1;
    rig.send(run);
    rig.run(1);
    rig.send(finish);
    rig.run(1);
    waitUntilIdle(rig);
    TEST_ASSERT_EQUAL_UINT32(2, s.result.count);
    TEST_ASSERT_FALSE(s.result.calibration);
    TEST_ASSERT_EQUAL_INT(1, s.result.recipeIndex);
}

void test_ended_run_does_not_affect_the_next_one(void) {
    Rig rig;
    rig.run(1);
    OvenCommand finish = {};
    finish.type = CMD_FINISH;
    rig.send(finish);
    rig.run(1);
    TEST_ASSERT_FALSE(rig.published.finishing);  // nothing to end
    rig.send(startCommand(CMD_START_REFLOW, 220.0f));
    rig.run(200);
    rig.send(finish);
    rig.run(1);
    TEST_ASSERT_TRUE(rig.published.finishing);
    waitUntilIdle(rig);
    rig.send(startCommand(CMD_START_REFLOW, 220.0f));
    rig.run(20);
    TEST_ASSERT_FALSE(rig.published.finishing);
    TEST_ASSERT_EQUAL_INT(STAGE_PREHEAT, rig.published.telemetry.stage);
}

void test_control_refuses_a_start_with_a_fault(void) {
    Rig rig;
    rig.sensorBroken = true;
    rig.run(1);
    rig.control.handle(startCommand(CMD_START_REFLOW, 220.0f), g_stubTimeUs);
    TEST_ASSERT_EQUAL_INT(OVEN_IDLE, rig.control.status().state);
}

void test_stop_cannot_be_acknowledged_while_too_hot(void) {
    Rig rig;
    rig.run(1);
    rig.offsets[1] = 270.0f;
    rig.run(1);
    TEST_ASSERT_EQUAL_INT(STOP_OVERTEMP, rig.published.stopReason);
    OvenCommand ack = {};
    ack.type = CMD_ACKNOWLEDGE;
    ack.stopCount = rig.stopCount();
    rig.send(ack);  // the menu would not send it yet
    rig.run(1);
    TEST_ASSERT_TRUE(rig.isStopped());
    TEST_ASSERT_EQUAL_INT(OVEN_STOPPED, rig.published.state);
    rig.offsets[1] = 0.0f;
    rig.run(1);
    TEST_ASSERT_TRUE(rig.isStopped());  // cooling down alone does not end the stop
    rig.send(ack);
    rig.run(1);
    TEST_ASSERT_FALSE(rig.isStopped());
    TEST_ASSERT_EQUAL_INT(OVEN_IDLE, rig.published.state);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_status_describes_the_run);
    RUN_TEST(test_samples_add_up_to_the_control_interval);
    RUN_TEST(test_warm_oven_is_not_cooled_at_the_start);
    RUN_TEST(test_calibration_adds_power_on_the_ramp);
    RUN_TEST(test_only_recipes_with_fine_tuning_are_tuned);
    RUN_TEST(test_oven_that_is_too_weak_stops);
    RUN_TEST(test_status_describes_the_calibration);
    RUN_TEST(test_ended_run_does_not_affect_the_next_one);
    RUN_TEST(test_control_refuses_a_start_with_a_fault);
    RUN_TEST(test_stop_cannot_be_acknowledged_while_too_hot);
    return UNITY_END();
}
