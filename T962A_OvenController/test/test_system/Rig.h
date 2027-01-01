#pragma once
// The whole firmware except main.cpp, with a simulated oven, keys, display and flash.
// Include it in one file of a program only.
#include "unity.h"
#include "nvs.h"
#include "esp_timer.h"
#include "../test_simulation/OvenSim.h"
#include "OvenControl.h"
#include "OvenUi.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#undef u8g2_DrawStr
extern "C" u8g2_uint_t u8g2_DrawStr(u8g2_t* u8g2, u8g2_uint_t x, u8g2_uint_t y, const char* text);

static std::string g_screen;
extern "C" u8g2_uint_t recordedDrawStr(u8g2_t*, u8g2_uint_t, u8g2_uint_t, const char* text) {
    g_screen += text;
    g_screen += '\n';
    return 0;
}
extern "C" uint8_t u8x8_gpio_and_delay_esp32(u8x8_t*, uint8_t, uint8_t, void*) {
    return 1;
}

// Everything between power-up and power-off
struct Rig : OvenLink, TemperatureSource {
    OvenSim oven;
    BresenhamPID pid;
    OvenControl control;
    OvenData data = {};
    DisplayRenderer display;
    ButtonDebouncer buttons;
    Buzzer buzzer;
    OvenUi ui;
    std::vector<OvenCommand> commands;
    OvenStatus published;

    float offsets[2] = {0.0f, 0.0f};
    int filterResets = 0;
    bool sensorBroken = false;
    bool mainsOn = true;
    bool heaterStuck = false;
    double halfCycles = 0.0;
    int64_t nextSampleUs;

    explicit Rig(float start = 25.0f, const OvenModel& model = OvenModel())
        : oven(model, start), control(pid, *this), ui(*this, data, display, buttons, buzzer) {
        g_stubTimeUs += 10000000;
        nextSampleUs = g_stubTimeUs;
        for (int i = 0; i < 40; i++)
            g_stubGpioLevel[i] = 1;
        g_stubGpioLevel[PIN_ESTOP] = 0;  // closed
        pid.init();
        BresenhamPID::clearEmergencyStop(BresenhamPID::stopCount());
        pid.reset();
        buzzer.init();
        ui.showMessage(loadData(data));
        offsets[0] = data.settings.tc1Offset;
        offsets[1] = data.settings.tc2Offset;
        display.init();
        published = control.status();
    }

    // OvenLink
    bool send(const OvenCommand& c) override {
        if (commands.size() >= 4)
            return false;
        commands.push_back(c);
        return true;
    }
    OvenStatus status() override {
        return published;
    }
    bool isStopped() override {
        return BresenhamPID::isEstopped();
    }
    uint32_t stopCount() override {
        return BresenhamPID::stopCount();
    }

    // TemperatureSource
    TemperatureData readSensors() override {
        TemperatureData t = {};
        t.tc1 = oven.sensor() + offsets[0];
        t.tc2 = oven.sensor() + offsets[1];
        t.avg = (t.tc1 + t.tc2) / 2;
        t.maxTemp = fmaxf(t.tc1, t.tc2);
        t.overTemp = t.maxTemp > OVERTEMP_C;
        t.fault = sensorBroken;
        return t;
    }
    void setCalibrationOffset(int sensor, float offset) override {
        offsets[sensor] = offset;
    }
    void resetFilters() override {
        filterResets++;
    }

    // One pass of the UI task, with everything else that happens in that time
    void pass() {
        g_stubTimeUs += UI_PERIOD_MS * 1000;
        halfCycles += UI_PERIOD_MS * 1000.0 / BresenhamPID::getHalfCycleUs();
        const int n = (int)halfCycles;
        halfCycles -= n;
        oven.advance(n, mainsOn, heaterStuck);
        if (g_stubTimeUs >= nextSampleUs) {
            for (const OvenCommand& c : commands)
                control.handle(c, g_stubTimeUs);
            commands.clear();
            control.sample(g_stubTimeUs);
            published = control.status();
            nextSampleUs += control.samplePeriodMs() * 1000;
        }
        g_screen.clear();
        ui.update();
    }
    void run(float seconds) {
        for (int i = 0; i < seconds * 1000 / UI_PERIOD_MS; i++)
            pass();
    }
    // Returns false if the text does not appear in time
    bool waitFor(const char* text, float seconds) {
        for (int i = 0; i < seconds * 1000 / UI_PERIOD_MS; i++) {
            pass();
            if (shows(text))
                return true;
        }
        return false;
    }
    void press(gpio_num_t pin, int times = 1) {
        for (int i = 0; i < times; i++) {
            g_stubGpioLevel[pin] = 0;
            run(0.12f);
            g_stubGpioLevel[pin] = 1;
            run(0.40f);
        }
    }
    // Opens or closes the E-STOP contact. Opening it also gives an interrupt.
    void stopButton(bool open) {
        g_stubGpioLevel[PIN_ESTOP] = open;
        if (open)
            g_stubGpioIsr[PIN_ESTOP](nullptr);
    }
    void up(int n = 1) {
        press(PIN_BTN_F1_UP, n);
    }
    void down(int n = 1) {
        press(PIN_BTN_F2_DOWN, n);
    }
    void left() {
        press(PIN_BTN_F3_LEFT);
    }
    void right(int n = 1) {
        press(PIN_BTN_F4_RIGHT, n);
    }
    void select() {
        press(PIN_BTN_S_SELECT);
    }
    bool shows(const char* text) const {
        return g_screen.find(text) != std::string::npos;
    }
    bool buzzing() {
        for (int i = 0; i < 20; i++) {
            pass();
            if (g_stubGpioLevel[PIN_BUZZER])
                return true;
        }
        return false;
    }
    bool outputsOff() const {
        return !g_stubGpioLevel[PIN_SSR_GATE] && !g_stubGpioLevel[PIN_COOLING_FAN_SSR] &&
               BresenhamPID::getHeaterDuty() == 0.0f;
    }
};

#define SHOWS(rig, text) TEST_ASSERT_TRUE_MESSAGE((rig).shows(text), (g_screen + "<" text ">").c_str())

void setUp(void) {
    g_stubNvs.clear();
    g_stubNvsWritesLeft = -1;
}
void tearDown(void) {}

static void storeRecipe(bool fineTune = false) {
    OvenData d = {};
    d.settings.maxBakeMin = 300;
    d.recipeCount = 1;
    ReflowRecipe& r = d.recipes[0];
    strcpy(r.name, "Test");
    r.preheatTemp = 150.0f;
    r.soakTemp = 180.0f;
    r.peakTemp = 220.0f;
    r.rampTimeSec = 150;
    r.soakTimeSec = 90;
    r.reflowTimeSec = 100;
    r.holdTimeSec = 20;
    r.fineTuneEnabled = fineTune;
    AITuner::setDefaultGains(r);
    TEST_ASSERT_NULL(saveSettings(d));
}
