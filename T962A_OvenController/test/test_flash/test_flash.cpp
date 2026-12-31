#include "unity.h"
#include "nvs.h"
#include "AITuner.h"
#include "Storage.h"
#include <cstdio>
#include <cstring>

void setUp(void) {
    g_stubNvs.clear();
    g_stubNvsWritesLeft = -1;
}
void tearDown(void) {}

static OvenData sample(int recipes) {
    OvenData d = {};
    d.settings = {true, 1.5f, -2.5f, 120};
    d.recipeCount = recipes;
    for (int i = 0; i < recipes; i++) {
        ReflowRecipe& r = d.recipes[i];
        snprintf(r.name, sizeof(r.name), "Recipe %d", i);
        r.preheatTemp = 150.0f;
        r.soakTemp = 180.0f;
        r.peakTemp = 230.0f + i;
        r.rampTimeSec = 90;
        r.soakTimeSec = 75;
        r.reflowTimeSec = 45;
        r.holdTimeSec = 10;
        AITuner::setDefaultGains(r);
    }
    return d;
}

static OvenData load(const char* expectedMessage = nullptr) {
    OvenData d = {};
    const char* message = loadData(d);
    if (expectedMessage)
        TEST_ASSERT_EQUAL_STRING(expectedMessage, message);
    else
        TEST_ASSERT_NULL(message);
    return d;
}

void test_first_start_uses_defaults(void) {
    OvenData d = load();
    TEST_ASSERT_EQUAL_INT(0, d.recipeCount);
    TEST_ASSERT_EQUAL_INT(300, d.settings.maxBakeMin);
    TEST_ASSERT_FALSE(d.settings.useFahrenheit);
    TEST_ASSERT_TRUE(d.settings.tc1Offset == 0.0f);
}

void test_everything_survives_a_restart(void) {
    OvenData in = sample(MAX_RECIPES);
    in.calib.heatRate[1] = 1.25f;
    in.calib.coolRate[2] = 0.75f;
    in.calib.heatDeadTimeMs = 9000;
    in.calib.coolDeadTimeMs = 7000;
    TEST_ASSERT_NULL(saveSettings(in));
    TEST_ASSERT_NULL(saveCalibration(in.calib));
    OvenData d = load();
    TEST_ASSERT_TRUE(d.settings.useFahrenheit);
    TEST_ASSERT_TRUE(d.settings.tc1Offset == 1.5f && d.settings.tc2Offset == -2.5f);
    TEST_ASSERT_EQUAL_INT(120, d.settings.maxBakeMin);
    TEST_ASSERT_EQUAL_INT(MAX_RECIPES, d.recipeCount);
    for (int i = 0; i < MAX_RECIPES; i++) {
        TEST_ASSERT_EQUAL_STRING(in.recipes[i].name, d.recipes[i].name);
        TEST_ASSERT_TRUE(d.recipes[i].peakTemp == in.recipes[i].peakTemp);
        TEST_ASSERT_EQUAL_INT(75, d.recipes[i].soakTimeSec);
    }
    TEST_ASSERT_TRUE(d.calib.heatRate[1] == 1.25f && d.calib.coolRate[2] == 0.75f);
    TEST_ASSERT_EQUAL_UINT32(9000, d.calib.heatDeadTimeMs);
    TEST_ASSERT_EQUAL_UINT32(7000, d.calib.coolDeadTimeMs);
}

void test_damaged_recipe_is_left_out(void) {
    saveSettings(sample(3));
    g_stubNvs[NVS_NAMESPACE]["rec1"][30] ^= 1;
    OvenData d = load("Damaged recipe removed");
    TEST_ASSERT_EQUAL_INT(2, d.recipeCount);
    TEST_ASSERT_EQUAL_STRING("Recipe 0", d.recipes[0].name);
    TEST_ASSERT_EQUAL_STRING("Recipe 2", d.recipes[1].name);
    TEST_ASSERT_NULL(saveSettings(d));
    TEST_ASSERT_EQUAL_INT(2, load().recipeCount);
    TEST_ASSERT_EQUAL_INT(0, g_stubNvs[NVS_NAMESPACE].count("rec2"));
}

void test_impossible_calibration_values_count_as_not_measured(void) {
    OvenData in = sample(1);
    in.calib.heatRate[0] = 500.0f;
    in.calib.heatRate[1] = 1.0f;
    in.calib.heatDeadTimeMs = 9000000;
    saveCalibration(in.calib);
    OvenData d = load();
    TEST_ASSERT_TRUE(d.calib.heatRate[0] == 0.0f && d.calib.heatRate[1] == 1.0f);
    TEST_ASSERT_EQUAL_UINT32(0, d.calib.heatDeadTimeMs);
}

// Stops the writing at every possible point. Whatever was stored must load without an invented or
// damaged recipe.
void test_power_cut_while_saving(void) {
    for (int writes = 0; writes < 40; writes++) {
        setUp();
        saveSettings(sample(3));
        OvenData changed = sample(3);
        for (int i = 1; i < 3; i++)  // delete the first recipe and add one
            changed.recipes[i - 1] = changed.recipes[i];
        strcpy(changed.recipes[2].name, "New");
        strcpy(changed.recipes[3].name, "New2");
        changed.recipes[3].peakTemp = 200.0f;
        AITuner::setDefaultGains(changed.recipes[3]);
        changed.recipeCount = 4;
        g_stubNvsWritesLeft = writes;
        const bool saved = saveSettings(changed) == nullptr;
        TEST_ASSERT_EQUAL(writes >= 10, saved);  // 5 settings, 4 recipes and the count
        g_stubNvsWritesLeft = -1;
        OvenData d = load();
        TEST_ASSERT_EQUAL_INT(saved ? 4 : 3, d.recipeCount);
        for (int i = 0; i < d.recipeCount; i++)
            TEST_ASSERT_TRUE(d.recipes[i].name[0] != '\0' && d.recipes[i].peakTemp >= 200.0f);
    }
}

// --- Recipes in the format of v1.11.0 ---
static void storeOldRecipes(int count) {
    nvs_handle_t nvs;
    nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    char key[24];
    for (int r = 0; r < count; r++) {
        snprintf(key, sizeof(key), "r%d_name", r);
        char name[24];
        snprintf(name, sizeof(name), "Old%d", r);
        nvs_set_str(nvs, key, name);
        const struct {
            const char* name;
            int32_t value;
        } values[] = {{"pre", 15000}, {"soak", 18000}, {"peak", 23500},
                      {"ramp", 90},   {"refl", 45},    {"hold", 10}};
        for (const auto& v : values) {
            snprintf(key, sizeof(key), "r%d_%s", r, v.name);
            nvs_set_i32(nvs, key, v.value);
        }
        for (int z = 0; z < PID_ZONES; z++) {
            snprintf(key, sizeof(key), "r%d_z%d_kp", r, z);
            nvs_set_i32(nvs, key, 2000);
        }
    }
    nvs_set_i32(nvs, "recipeCount", count);
}

static void checkConverted(const OvenData& d, int count) {
    TEST_ASSERT_EQUAL_INT(count, d.recipeCount);
    for (int r = 0; r < count; r++) {
        char name[24];
        snprintf(name, sizeof(name), "Old%d", r);
        TEST_ASSERT_EQUAL_STRING(name, d.recipes[r].name);
        TEST_ASSERT_TRUE(d.recipes[r].peakTemp == 235.0f);
        TEST_ASSERT_EQUAL_INT(90, d.recipes[r].rampTimeSec);
        TEST_ASSERT_EQUAL_INT(DEFAULT_SOAK_SEC, d.recipes[r].soakTimeSec);
        TEST_ASSERT_TRUE(d.recipes[r].heaterGains[0].kp == DEFAULT_KP);
    }
}

void test_old_recipes_are_converted(void) {
    storeOldRecipes(MAX_RECIPES);
    checkConverted(load(), MAX_RECIPES);
    TEST_ASSERT_EQUAL_INT(0, g_stubNvs[NVS_NAMESPACE].count("r0_name"));
    TEST_ASSERT_EQUAL_INT(0, g_stubNvs[NVS_NAMESPACE].count("r9_z4_kp"));
    checkConverted(load(), MAX_RECIPES);  // now from the new format
}

void test_power_cut_while_converting_loses_nothing(void) {
    for (int writes = 0; writes < 45; writes++) {
        setUp();
        storeOldRecipes(3);
        g_stubNvsWritesLeft = writes;
        OvenData d = {};
        loadData(d);
        checkConverted(d, 3);
        g_stubNvsWritesLeft = -1;
        checkConverted(load(), 3);
    }
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_first_start_uses_defaults);
    RUN_TEST(test_everything_survives_a_restart);
    RUN_TEST(test_damaged_recipe_is_left_out);
    RUN_TEST(test_impossible_calibration_values_count_as_not_measured);
    RUN_TEST(test_power_cut_while_saving);
    RUN_TEST(test_old_recipes_are_converted);
    RUN_TEST(test_power_cut_while_converting_loses_nothing);
    return UNITY_END();
}
