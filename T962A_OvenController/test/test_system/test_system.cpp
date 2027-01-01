// Operates the whole firmware by its keys and reads its screen, with a simulated oven
#include "Rig.h"

static std::unique_ptr<Rig> startedRun(bool fineTune = false) {
    storeRecipe(fineTune);
    std::unique_ptr<Rig> rig(new Rig());
    rig->run(1);
    rig->select();
    SHOWS(*rig, "=== Recipes ===");
    rig->select();
    SHOWS(*rig, "PREHEAT");
    return rig;
}

void test_complete_reflow_run(void) {
    std::unique_ptr<Rig> rig = startedRun(true);
    float peak = 0.0f;
    bool seen[8] = {};
    for (int s = 0; s < 1500 && rig->published.state != OVEN_IDLE; s++) {
        rig->run(1);
        peak = fmaxf(peak, rig->oven.oven());
        seen[rig->published.telemetry.stage] = true;
    }
    TEST_ASSERT_EQUAL_INT(OVEN_IDLE, rig->published.state);
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 220.0f, peak);
    TEST_ASSERT_TRUE(seen[STAGE_PREHEAT] && seen[STAGE_SOAK] && seen[STAGE_REFLOW] &&
                     seen[STAGE_HOLD] && seen[STAGE_COOLDOWN]);
    TEST_ASSERT_TRUE(rig->oven.sensor() <= COOLDOWN_END_C + 1.0f);
    TEST_ASSERT_TRUE(rig->outputsOff());
    // Tuned gains are kept after a restart
    const PidGains* tuned = rig->data.recipes[0].heaterGains;
    TEST_ASSERT_TRUE(memcmp(tuned, rig->published.result.heaterGains, sizeof(PidGains) * 5) == 0);
    OvenData stored = {};
    loadData(stored);
    TEST_ASSERT_TRUE(memcmp(tuned, stored.recipes[0].heaterGains, sizeof(PidGains) * 5) == 0);
    rig->run(6);
    TEST_ASSERT_FALSE(rig->buzzing());
    // A second run starts from the beginning
    SHOWS(*rig, "=== Recipes ===");
    rig->select();
    rig->run(3);
    TEST_ASSERT_TRUE(rig->published.telemetry.elapsedSec < 5);
}

void test_estop_button(void) {
    std::unique_ptr<Rig> rig = startedRun();
    rig->run(60);
    TEST_ASSERT_TRUE(BresenhamPID::getHeaterDuty() > 0.0f);
    rig->press(PIN_BTN_S_SELECT);  // must not count as an acknowledgement
    rig->stopButton(true);
    TEST_ASSERT_TRUE(rig->outputsOff());  // before any task runs
    rig->pass();
    SHOWS(*rig, "EMERGENCY STOP");
    rig->run(1);
    SHOWS(*rig, "Release E-STOP, or");
    rig->select();
    TEST_ASSERT_TRUE(rig->isStopped());
    TEST_ASSERT_TRUE(rig->buzzing());
    rig->run(30);
    rig->stopButton(false);
    rig->run(30);
    SHOWS(*rig, "Press SELECT to");
    SHOWS(*rig, "E-STOP pressed");
    TEST_ASSERT_EQUAL_INT(STOP_BUTTON, rig->published.stopReason);
    TEST_ASSERT_TRUE(rig->outputsOff());
    TEST_ASSERT_TRUE(rig->buzzing());
    rig->select();
    SHOWS(*rig, "=== Menu ===");
    TEST_ASSERT_EQUAL_INT(STOP_NONE, rig->published.stopReason);
    TEST_ASSERT_FALSE(rig->buzzing());
    rig->run(30);
    TEST_ASSERT_TRUE(rig->outputsOff());
    TEST_ASSERT_EQUAL_INT(OVEN_IDLE, rig->published.state);
}

void test_key_press_at_the_moment_of_a_stop_is_no_acknowledgement(void) {
    // Number of passes until a key press is accepted
    std::unique_ptr<Rig> rig = startedRun();
    ButtonDebouncer probe;
    for (int i = 0; i < 10; i++) {
        rig->pass();
        probe.update();
    }
    int passes = 0;
    g_stubGpioLevel[PIN_BTN_S_SELECT] = 0;
    while (!probe.isPressed(PIN_BTN_S_SELECT) && passes < 20) {
        rig->pass();
        probe.update();
        passes++;
    }
    g_stubGpioLevel[PIN_BTN_S_SELECT] = 1;

    // Temperatures are checked only every few passes, so try until both fall into the same one
    int hits = 0;
    for (int shift = 0; shift < 12; shift++) {
        setUp();
        rig = startedRun();
        rig->run(5);
        for (int i = 0; i < shift; i++)
            rig->pass();
        g_stubGpioLevel[PIN_BTN_S_SELECT] = 0;
        for (int i = 0; i < passes - 1; i++)
            rig->pass();
        rig->sensorBroken = true;
        rig->pass();
        if (!rig->isStopped())
            continue;
        hits++;
        rig->run(1);
        g_stubGpioLevel[PIN_BTN_S_SELECT] = 1;
        rig->run(1);
        TEST_ASSERT_TRUE(rig->isStopped());
        rig->select();
        TEST_ASSERT_FALSE(rig->isStopped());
    }
    TEST_ASSERT_GREATER_THAN_INT(0, hits);
}

void test_second_stop_is_not_cleared_by_an_earlier_acknowledgement(void) {
    std::unique_ptr<Rig> rig = startedRun();
    rig->run(10);
    BresenhamPID::emergencyStop();
    rig->run(1);
    OvenCommand ack = {};
    ack.type = CMD_ACKNOWLEDGE;
    ack.stopCount = rig->stopCount();
    rig->send(ack);
    BresenhamPID::emergencyStop();  // before the control task handles the acknowledgement
    rig->run(1);
    TEST_ASSERT_TRUE(rig->isStopped());
    SHOWS(*rig, "EMERGENCY STOP");
}

void test_faults_stop_a_run(void) {
    struct {
        const char* reason;
        void (*cause)(Rig&);
    } const faults[] = {{"Sensor fault", [](Rig& r) { r.sensorBroken = true; }},
                        {"No mains signal", [](Rig& r) { r.mainsOn = false; }},
                        {"Over-temperature", [](Rig& r) { r.offsets[1] = 270.0f; }}};
    for (const auto& f : faults) {
        setUp();
        std::unique_ptr<Rig> rig = startedRun();
        rig->run(20);
        f.cause(*rig);
        TEST_ASSERT_TRUE_MESSAGE(rig->waitFor(f.reason, 1.5f), f.reason);
        TEST_ASSERT_TRUE(rig->outputsOff());
        TEST_ASSERT_TRUE(rig->buzzing());
    }
}

void test_stuck_heater_is_reported_after_an_estop(void) {
    std::unique_ptr<Rig> rig = startedRun();
    rig->run(30);
    rig->heaterStuck = true;
    rig->stopButton(true);
    rig->run(1);
    rig->stopButton(false);
    TEST_ASSERT_TRUE(rig->waitFor("HEATER STUCK ON", 180));
    SHOWS(*rig, "Disconnect mains power!");
    rig->select();
    SHOWS(*rig, "HEATER STUCK ON");
    rig->heaterStuck = false;
    TEST_ASSERT_TRUE(rig->waitFor("Press SELECT to", 600));
    rig->select();
    SHOWS(*rig, "=== Menu ===");
}

void test_run_cannot_start_with_a_fault(void) {
    storeRecipe();
    Rig rig;
    rig.sensorBroken = true;
    rig.run(1);
    rig.select();
    rig.select();
    SHOWS(rig, "Cannot start: sensors");
    rig.run(4);
    SHOWS(rig, "=== Recipes ===");
    TEST_ASSERT_EQUAL_INT(OVEN_IDLE, rig.published.state);
}

void test_control_refuses_an_unsafe_or_repeated_start(void) {
    std::unique_ptr<Rig> rig = startedRun();
    rig->run(100);
    const uint32_t elapsed = rig->published.telemetry.elapsedSec;
    OvenCommand c = {};
    c.type = CMD_START_BAKE;
    rig->send(c);
    rig->run(3);
    TEST_ASSERT_EQUAL_INT(OVEN_REFLOW, rig->published.state);
    TEST_ASSERT_TRUE(rig->published.telemetry.elapsedSec >= elapsed);
    BresenhamPID::emergencyStop();
    rig->control.handle(c, g_stubTimeUs);  // the control task has not noticed the stop yet
    TEST_ASSERT_EQUAL_INT(OVEN_REFLOW, rig->control.status().state);
    rig->run(1);
    rig->control.handle(c, g_stubTimeUs);
    TEST_ASSERT_EQUAL_INT(OVEN_STOPPED, rig->control.status().state);
    rig->run(3);
    TEST_ASSERT_EQUAL_INT(OVEN_STOPPED, rig->published.state);
    TEST_ASSERT_TRUE(rig->outputsOff());
}

void test_run_can_be_ended_with_two_presses(void) {
    std::unique_ptr<Rig> rig = startedRun(true);
    rig->run(250);
    rig->select();
    SHOWS(*rig, "Press S again to stop");
    rig->run(4);
    SHOWS(*rig, "S:Stop");
    rig->select();
    rig->select();
    SHOWS(*rig, "Stopped, cooling down");
    rig->run(3);
    TEST_ASSERT_TRUE(BresenhamPID::getHeaterDuty() == 0.0f);
    SHOWS(*rig, "COOLDOWN");
    rig->right();
    SHOWS(*rig, "Plot SP:");
    TEST_ASSERT_TRUE(rig->waitFor("=== Recipes ===", 600));
    TEST_ASSERT_FALSE(rig->published.result.tuned);
}

void test_bake(void) {
    Rig rig;
    rig.run(1);
    rig.down(3);
    rig.select();
    SHOWS(rig, "=== Bake Mode ===");
    rig.up(2);
    rig.right();
    rig.down(20);
    SHOWS(rig, "Dur:  10min");
    rig.select();
    TEST_ASSERT_EQUAL_INT(OVEN_BAKE, rig.published.state);
    rig.run(600);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 110.0f, rig.oven.oven());
    TEST_ASSERT_TRUE(rig.waitFor("=== Bake Mode ===", 600));
    TEST_ASSERT_TRUE(rig.outputsOff());
}

void test_calibration(void) {
    storeRecipe();
    Rig rig;
    rig.run(1);
    rig.up();
    rig.select();
    rig.down();
    rig.select();
    rig.select();
    SHOWS(rig, "=HEAT Z1/5");
    rig.run(20);
    rig.select();  // cancel
    SHOWS(rig, "= Calibration =");
    rig.run(1);
    TEST_ASSERT_TRUE(rig.outputsOff());
    TEST_ASSERT_EQUAL_UINT32(0, rig.data.calibSeq);
    rig.select();
    rig.select();
    TEST_ASSERT_TRUE(rig.waitFor("= Results (C/s) =", 900));
    rig.select();
    TEST_ASSERT_EQUAL_UINT32(1, rig.data.calibSeq);
    OvenData stored = {};
    TEST_ASSERT_NULL(loadData(stored));
    TEST_ASSERT_EQUAL_UINT32(1, stored.calibSeq);
    TEST_ASSERT_TRUE(stored.calib.heatRate[0] > 0.5f);
    TEST_ASSERT_TRUE(stored.recipes[0].heaterGains[0].kp != DEFAULT_KP);
}

void test_create_rename_and_delete_recipes(void) {
    Rig rig;
    rig.run(1);
    rig.select();
    SHOWS(rig, "No recipes yet");
    rig.run(4);
    rig.down();
    for (int i = 0; i < 2; i++) {  // New1 and New2
        rig.select();
        SHOWS(rig, "=Edit Recipe=");
        rig.right(4);
        rig.up(3);
        rig.select();
        SHOWS(rig, "=== Menu ===");
    }
    TEST_ASSERT_EQUAL_INT(75, rig.data.recipes[1].soakTimeSec);
    rig.down();
    rig.select();
    rig.select();
    SHOWS(rig, "Edit values");
    rig.down();
    rig.select();
    SHOWS(rig, "= Rename =");
    rig.right(3);
    rig.up();  // New1 becomes New2, which exists
    rig.select();
    SHOWS(rig, "Name already used");
    rig.run(4);
    rig.up();
    rig.select();
    SHOWS(rig, "New3");
    rig.select();
    rig.up();
    rig.select();
    SHOWS(rig, "= Delete recipe? =");
    rig.select();
    TEST_ASSERT_EQUAL_INT(1, rig.data.recipeCount);
    OvenData stored = {};
    loadData(stored);
    TEST_ASSERT_EQUAL_INT(1, stored.recipeCount);
    TEST_ASSERT_EQUAL_STRING("New2", stored.recipes[0].name);
}

void test_full_list_and_failed_saving_are_reported(void) {
    Rig rig;
    rig.run(1);
    rig.down();
    for (int i = 0; i < MAX_RECIPES; i++) {
        rig.select();
        rig.select();
    }
    TEST_ASSERT_EQUAL_INT(MAX_RECIPES, rig.data.recipeCount);
    rig.select();
    SHOWS(rig, "Recipe list full!");
    rig.run(4);
    rig.down(3);
    rig.select();
    SHOWS(rig, "=== Settings ===");
    g_stubNvsWritesLeft = 0;
    rig.left();
    SHOWS(rig, "Saving failed!");
}

void test_offsets_and_settings(void) {
    Rig rig;
    rig.run(1);
    rig.up();
    rig.select();
    rig.select();
    SHOWS(rig, "= TC Offsets =");
    g_stubGpioLevel[PIN_BTN_F1_UP] = 0;  // held, so that it repeats
    rig.run(10);
    g_stubGpioLevel[PIN_BTN_F1_UP] = 1;
    rig.run(1);
    TEST_ASSERT_TRUE(rig.data.settings.tc1Offset == MAX_TC_OFFSET_C);
    TEST_ASSERT_TRUE(rig.offsets[0] == MAX_TC_OFFSET_C);  // reached the sensors
    rig.select();
    TEST_ASSERT_TRUE(rig.offsets[0] == 0.0f);
    rig.right();
    rig.down(3);
    TEST_ASSERT_TRUE(rig.offsets[0] == 0.0f && rig.offsets[1] == -1.5f);
    rig.left();
    rig.left();
    rig.up();
    rig.select();
    rig.up();
    rig.right();
    rig.down();
    rig.left();
    OvenData stored = {};
    loadData(stored);
    TEST_ASSERT_TRUE(stored.settings.tc2Offset == -1.5f);
    TEST_ASSERT_TRUE(stored.settings.useFahrenheit);
    TEST_ASSERT_EQUAL_INT(295, stored.settings.maxBakeMin);
}

void test_restart_after_a_crash_must_be_acknowledged(void) {
    Rig rig;
    rig.control.beginStopped(STOP_RESTART);
    rig.published = rig.control.status();
    rig.run(1);
    SHOWS(rig, "Controller restarted");
    TEST_ASSERT_FALSE(rig.buzzing());
    rig.select();
    SHOWS(rig, "=== Menu ===");
}

void test_stop_button_works_without_its_interrupt(void) {
    std::unique_ptr<Rig> rig = startedRun();
    rig->run(60);
    g_stubGpioLevel[PIN_ESTOP] = 1;
    rig->run(0.5f);
    TEST_ASSERT_TRUE(rig->outputsOff());
    SHOWS(*rig, "E-STOP pressed");
}

void test_short_press_of_the_stop_button_is_enough(void) {
    std::unique_ptr<Rig> rig = startedRun();
    rig->run(60);
    rig->stopButton(true);
    rig->stopButton(false);
    rig->run(1);
    SHOWS(*rig, "E-STOP pressed");
    SHOWS(*rig, "Press SELECT to");
    TEST_ASSERT_TRUE(rig->buzzing());
}

void test_broken_stop_wire_prevents_everything(void) {
    storeRecipe();
    Rig rig;
    rig.stopButton(true);  // in the menu
    rig.run(1);
    SHOWS(rig, "Release E-STOP, or");
    rig.select();
    rig.select();
    TEST_ASSERT_EQUAL_INT(OVEN_STOPPED, rig.published.state);
    TEST_ASSERT_TRUE(rig.outputsOff());
}

void test_stop_button_after_a_restart(void) {
    Rig rig;
    rig.control.beginStopped(STOP_RESTART);
    rig.published = rig.control.status();
    rig.run(1);
    SHOWS(rig, "Controller restarted");
    rig.stopButton(true);
    rig.run(1);
    SHOWS(rig, "E-STOP pressed");
    TEST_ASSERT_TRUE(rig.buzzing());
    rig.stopButton(false);
    rig.run(1);
    rig.select();
    SHOWS(rig, "=== Menu ===");
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_complete_reflow_run);
    RUN_TEST(test_estop_button);
    RUN_TEST(test_key_press_at_the_moment_of_a_stop_is_no_acknowledgement);
    RUN_TEST(test_second_stop_is_not_cleared_by_an_earlier_acknowledgement);
    RUN_TEST(test_faults_stop_a_run);
    RUN_TEST(test_stuck_heater_is_reported_after_an_estop);
    RUN_TEST(test_run_cannot_start_with_a_fault);
    RUN_TEST(test_control_refuses_an_unsafe_or_repeated_start);
    RUN_TEST(test_run_can_be_ended_with_two_presses);
    RUN_TEST(test_bake);
    RUN_TEST(test_calibration);
    RUN_TEST(test_create_rename_and_delete_recipes);
    RUN_TEST(test_full_list_and_failed_saving_are_reported);
    RUN_TEST(test_offsets_and_settings);
    RUN_TEST(test_restart_after_a_crash_must_be_acknowledged);
    RUN_TEST(test_stop_button_works_without_its_interrupt);
    RUN_TEST(test_short_press_of_the_stop_button_is_enough);
    RUN_TEST(test_broken_stop_wire_prevents_everything);
    RUN_TEST(test_stop_button_after_a_restart);
    return UNITY_END();
}
