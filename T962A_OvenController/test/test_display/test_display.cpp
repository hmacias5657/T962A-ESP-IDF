#include "unity.h"
#include "DisplayRenderer.h"
#include "SafetyMonitor.h"
#include "TempHistory.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// The real driver, so that the pin assignment is tested as well
extern "C" {
#include "../../components/u8g2/u8x8_esp32.c"
}

// --- Simulated KS0108 display, which only sees the pins ---
static uint8_t g_lcd[8][DISPLAY_WIDTH];
static int g_lcdPage[2], g_lcdColumn[2];
static bool g_lcdOn[2];

static void lcdPinChange(gpio_num_t pin, uint32_t level) {
    if (pin != PIN_LCD_E || level != 0 || g_stubGpioLevel[PIN_LCD_E] == 0)
        return;  // data is taken over when E falls
    const gpio_num_t data[] = {PIN_LCD_D0, PIN_LCD_D1, PIN_LCD_D2, PIN_LCD_D3,
                               PIN_LCD_D4, PIN_LCD_D5, PIN_LCD_D6, PIN_LCD_D7};
    uint8_t value = 0;
    for (int i = 0; i < 8; i++)
        value |= (uint8_t)(g_stubGpioLevel[data[i]] << i);
    const gpio_num_t select[] = {PIN_LCD_CS1, PIN_LCD_CS2};
    for (int chip = 0; chip < 2; chip++) {
        if (!g_stubGpioLevel[select[chip]])
            continue;
        if (g_stubGpioLevel[PIN_LCD_RS]) {
            g_lcd[g_lcdPage[chip]][chip * 64 + g_lcdColumn[chip]] = value;
            g_lcdColumn[chip] = (g_lcdColumn[chip] + 1) % 64;
        } else if ((value & 0xC0) == 0x40) {
            g_lcdColumn[chip] = value & 0x3F;
        } else if ((value & 0xF8) == 0xB8) {
            g_lcdPage[chip] = value & 7;
        } else if ((value & 0xFE) == 0x3E) {
            g_lcdOn[chip] = value & 1;
        }
    }
}

// --- Checks every text that DisplayRenderer draws ---
struct Box {
    int x0, y0, x1, y1;
    std::string text;
};
static std::vector<Box> g_texts;
static u8g2_t* g_u8g2 = nullptr;
static u8g2_t g_scratch;
static uint8_t g_scratchBuffer[1024];

static uint8_t noHardware(u8x8_t*, uint8_t, uint8_t, void*) {
    return 1;
}

extern "C" u8g2_uint_t checkedDrawStr(u8g2_t* u8g2, u8g2_uint_t x, u8g2_uint_t y,
                                      const char* text) {
    g_u8g2 = u8g2;
    // Rows that the text really uses, measured by drawing it in the middle of a spare screen
    u8g2_ClearBuffer(&g_scratch);
    u8g2_DrawStr(&g_scratch, 0, 24, text);
    int top = 99, bottom = -99;
    for (int row = 0; row < 64; row++) {
        for (int column = 0; column < 128; column++) {
            if (u8g2_GetBufferPtr(&g_scratch)[row / 8 * 128 + column] >> (row % 8) & 1) {
                top = row < top ? row : top;
                bottom = row;
            }
        }
    }
    if (bottom >= top) {
        g_texts.push_back({(int)x, (int)y + top - 24, (int)x + 5 * (int)strlen(text) - 1,
                           (int)y + bottom - 24, text});
    }
    return u8g2_DrawStr(u8g2, x, y, text);
}

static DisplayRenderer g_display;
static char g_problem[200];

// Called after each screen
static void check(void) {
    g_problem[0] = '\0';
    for (size_t i = 0; i < g_texts.size(); i++) {
        const Box& a = g_texts[i];
        if (a.x0 < 0 || a.y0 < 0 || a.x1 >= DISPLAY_WIDTH || a.y1 >= DISPLAY_HEIGHT)
            snprintf(g_problem, sizeof(g_problem), "Outside the screen: %s", a.text.c_str());
        for (size_t j = 0; j < i; j++) {
            const Box& b = g_texts[j];
            if (a.x0 <= b.x1 && b.x0 <= a.x1 && a.y0 <= b.y1 && b.y0 <= a.y1)
                snprintf(g_problem, sizeof(g_problem), "Overlap: %s / %s", a.text.c_str(),
                         b.text.c_str());
        }
    }
    TEST_ASSERT_GREATER_THAN_INT(0, (int)g_texts.size());
    g_texts.clear();
    TEST_ASSERT_EQUAL_STRING("", g_problem);
    // The display shows exactly what was drawn
    TEST_ASSERT_EQUAL_MEMORY(u8g2_GetBufferPtr(g_u8g2), g_lcd, sizeof(g_lcd));
}

void setUp(void) {
    g_texts.clear();
}
void tearDown(void) {}

// Longest texts and largest values that can occur
static ReflowRecipe wideRecipe(void) {
    ReflowRecipe r = {};
    memset(r.name, 'W', MAX_RECIPE_NAME_LEN - 1);
    r.preheatTemp = r.soakTemp = r.peakTemp = MAX_SETPOINT_C;
    r.rampTimeSec = MAX_RAMP_SEC;
    r.soakTimeSec = MAX_SOAK_SEC;
    r.reflowTimeSec = MAX_REFLOW_SEC;
    r.holdTimeSec = MAX_HOLD_SEC;
    for (int z = 0; z < PID_ZONES; z++) {
        r.heaterGains[z] = {FINE_TUNE_KP_MAX, FINE_TUNE_KI_MAX, FINE_TUNE_KD_MAX};
        r.coolingGains[z] = {FINE_TUNE_KP_MAX, 0.0f, 0.0f};
    }
    return r;
}
static const TemperatureData HOT = {289.4f, 289.4f, 289.4f, 0.0f, 289.4f, false, false};

void test_display_pins_are_outputs_and_the_display_is_on(void) {
    const gpio_num_t pins[] = {PIN_LCD_D0, PIN_LCD_D1, PIN_LCD_D2, PIN_LCD_D3, PIN_LCD_D4,
                               PIN_LCD_D5, PIN_LCD_D6, PIN_LCD_D7, PIN_LCD_E,  PIN_LCD_RS,
                               PIN_LCD_CS1, PIN_LCD_CS2};
    uint64_t expected = 0;
    for (gpio_num_t pin : pins)
        expected |= 1ULL << pin;
    TEST_ASSERT_TRUE(g_stubGpioOutputs == expected);
    TEST_ASSERT_TRUE(g_lcdOn[0] && g_lcdOn[1]);
}

void test_menus_fit(void) {
    g_display.splash("99.99.99", 60.0f);
    check();
    g_display.splash("99.99.99", 0.0f);
    check();
    ReflowRecipe recipes[MAX_RECIPES];
    for (ReflowRecipe& r : recipes)
        r = wideRecipe();
    for (int f = 0; f < 2; f++) {
        g_display.setUseFahrenheit(f);
        for (int i = 0; i < 6; i++) {
            g_display.renderMainMenu(i);
            check();
        }
        for (int i = 0; i < MAX_RECIPES; i++) {
            g_display.renderRecipeList(recipes, MAX_RECIPES, i);
            check();
        }
        g_display.renderRecipeList(recipes, 0, 0);
        check();
        for (int i = 0; i < 8; i++) {
            g_display.renderRecipeEdit(recipes[0], i);
            check();
        }
        for (int i = 0; i < 3; i++) {
            g_display.renderRecipeActions(recipes[0].name, i);
            check();
            g_display.renderCalibSubmenu(i);
            check();
        }
        g_display.renderRename(recipes[0].name, MAX_RECIPE_NAME_LEN - 2);
        check();
        g_display.renderDeleteRecipe(recipes[0].name);
        check();
        for (int i = 0; i < 2; i++) {
            TemperatureData temps = HOT;
            temps.fault = i;
            const SystemSettings s = {f != 0, -MAX_TC_OFFSET_C, MAX_TC_OFFSET_C,
                                      MAX_BAKE_LIMIT_MIN};
            g_display.renderSettings(s, i);
            check();
            g_display.renderOffsets(s, temps, i);
            check();
            const BakeSettings bake = {(uint16_t)MAX_SETPOINT_C, MAX_BAKE_LIMIT_MIN};
            g_display.renderBakeSetup(bake, i);
            check();
        }
    }
}

void test_run_screens_fit(void) {
    TempHistory history;
    for (int i = 0; i < 200; i++)
        history.push(25.0f + 1.3f * i);
    const char* hints[] = {"S:Stop", "Press S again to stop", "Stopped, cooling down"};
    for (int f = 0; f < 2; f++) {
        g_display.setUseFahrenheit(f);
        for (int stage = STAGE_IDLE; stage <= STAGE_COMPLETE; stage++) {
            ThermalTelemetry t = {MAX_SETPOINT_C,       289.0f, 1.0f, 1.0f, 999 * 60 + 59,
                                  (ReflowStage)stage, HOT,    true};
            g_display.renderRunning(t, hints[stage % 3]);
            check();
            g_display.renderLivePlot(history.data(), history.count(), MAX_SETPOINT_C,
                                     hints[stage % 3]);
            check();
        }
        for (int reason = STOP_NONE; reason <= STOP_HEATER_STUCK; reason++) {
            g_display.renderEstop(stopReasonText((StopReason)reason), "Disconnect mains power!",
                                  "Then let oven cool.", HOT);
            check();
        }
        g_display.renderCalibTestRunning(false, 5, 289.0f, 9.9f, 9.9f, 5999, history.data(),
                                         history.count());
        check();
        g_display.renderCalibTestRunning(true, 5, 289.0f, -9.9f, -9.9f, 5999, history.data(),
                                         history.count());
        check();
    }
}

void test_calibration_screens_fit(void) {
    const float slow[PID_ZONES] = {0.1f, 9.94f, 9.95f, 1.0f, 2.0f};
    const float fast[PID_ZONES] = {20.0f, 20.0f, 20.0f, 20.0f, 20.0f};
    const ReflowRecipe recipe = wideRecipe();
    ReflowRecipe recipes[MAX_RECIPES];
    for (ReflowRecipe& r : recipes)
        r = recipe;
    for (int f = 0; f < 2; f++) {
        g_display.setUseFahrenheit(f);
        g_display.renderCalibTestResults(MAX_RAMP_SEC, MAX_RAMP_SEC, MAX_REFLOW_SEC, MAX_REFLOW_SEC,
                                         slow, fast, 300000, 300000, MAX_RECIPES);
        check();
        for (int page = 0; page < 3; page++) {
            g_display.renderCalibInfo(MAX_RECIPES - 1, MAX_RECIPES, recipes, slow, fast, 300000,
                                      300000, page);
            check();
            g_display.renderCalibInfo(0, 0, recipes, slow, fast, 0, 0, page);
            check();
        }
    }
}

int main(void) {
    g_stubGpioHook = lcdPinChange;
    u8g2_Setup_ks0108_128x64_f(&g_scratch, U8G2_R0, noHardware, noHardware);
    g_scratch.tile_buf_ptr = g_scratchBuffer;  // by default all screens share one buffer
    u8g2_SetFont(&g_scratch, u8g2_font_5x7_tr);
    u8g2_SetFontRefHeightText(&g_scratch);
    u8g2_SetFontPosTop(&g_scratch);
    g_display.init();
    UNITY_BEGIN();
    RUN_TEST(test_display_pins_are_outputs_and_the_display_is_on);
    RUN_TEST(test_menus_fit);
    RUN_TEST(test_run_screens_fit);
    RUN_TEST(test_calibration_screens_fit);
    return UNITY_END();
}
