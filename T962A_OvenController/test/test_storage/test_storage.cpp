#include "unity.h"
#include "RecipeRecord.h"
#include "AITuner.h"
#include "TempHistory.h"
#include <cmath>
#include <cstring>

void setUp(void) {}
void tearDown(void) {}

static ReflowRecipe sample(void) {
    ReflowRecipe r = {};
    strcpy(r.name, "LeadFree");
    r.preheatTemp = 150.0f;
    r.soakTemp = 180.0f;
    r.peakTemp = 245.0f;
    r.rampTimeSec = 90;
    r.soakTimeSec = 75;
    r.reflowTimeSec = 60;
    r.holdTimeSec = 15;
    r.fineTuneEnabled = true;
    r.tuneSeq = 7;
    for (int z = 0; z < PID_ZONES; z++) {
        r.heaterGains[z] = {4.0f + z, 0.03f + 0.01f * z, 40.0f + z};
        r.coolingGains[z] = {5.0f + z, 0.01f + 0.01f * z, 1.0f + z};
    }
    return r;
}

void test_recipe_survives_saving(void) {
    ReflowRecipe in = sample(), out = {};
    RecipeRecord rec;
    encodeRecipe(in, rec);
    TEST_ASSERT_TRUE(decodeRecipe(rec, sizeof(rec), out));
    TEST_ASSERT_EQUAL_STRING("LeadFree", out.name);
    TEST_ASSERT_TRUE(out.preheatTemp == 150.0f && out.soakTemp == 180.0f && out.peakTemp == 245.0f);
    TEST_ASSERT_EQUAL_INT(90, out.rampTimeSec);
    TEST_ASSERT_EQUAL_INT(75, out.soakTimeSec);  // was lost before
    TEST_ASSERT_EQUAL_INT(60, out.reflowTimeSec);
    TEST_ASSERT_EQUAL_INT(15, out.holdTimeSec);
    TEST_ASSERT_TRUE(out.fineTuneEnabled);
    TEST_ASSERT_EQUAL_UINT32(7, out.tuneSeq);
    for (int z = 0; z < PID_ZONES; z++) {
        TEST_ASSERT_TRUE(out.heaterGains[z].kp == in.heaterGains[z].kp);
        TEST_ASSERT_TRUE(out.heaterGains[z].ki == in.heaterGains[z].ki);
        TEST_ASSERT_TRUE(out.heaterGains[z].kd == in.heaterGains[z].kd);
        TEST_ASSERT_TRUE(out.coolingGains[z].kp == in.coolingGains[z].kp);
        TEST_ASSERT_TRUE(out.coolingGains[z].ki == in.coolingGains[z].ki);
        TEST_ASSERT_TRUE(out.coolingGains[z].kd == in.coolingGains[z].kd);
    }
    in.fineTuneEnabled = false;
    strcpy(in.name, "~A name of 23 characters");
    in.name[MAX_RECIPE_NAME_LEN - 1] = 0;
    encodeRecipe(in, rec);
    TEST_ASSERT_TRUE(decodeRecipe(rec, sizeof(rec), out));
    TEST_ASSERT_FALSE(out.fineTuneEnabled);
    TEST_ASSERT_EQUAL_STRING(in.name, out.name);
}

void test_any_damaged_byte_is_detected(void) {
    RecipeRecord rec;
    encodeRecipe(sample(), rec);
    for (size_t i = 0; i < sizeof(rec); i++) {
        RecipeRecord bad = rec;
        reinterpret_cast<uint8_t*>(&bad)[i] ^= 0x10;
        ReflowRecipe out = {};
        strcpy(out.name, "unchanged");
        TEST_ASSERT_FALSE(decodeRecipe(bad, sizeof(bad), out));
        TEST_ASSERT_EQUAL_STRING("unchanged", out.name);
    }
    ReflowRecipe out = {};
    TEST_ASSERT_FALSE(decodeRecipe(rec, sizeof(rec) - 1, out));
}

// The stored layout must not change without a new version number
void test_record_layout_is_fixed(void) {
    TEST_ASSERT_EQUAL_INT(1, RECIPE_RECORD_VERSION);
    TEST_ASSERT_EQUAL_INT(1 + 24 + 12 + 8 + 1 + 4 + 120 + 4, sizeof(RecipeRecord));
    // Checksum and content of a known record, calculated separately (CRC-32, as in zlib)
    RecipeRecord rec;
    memset(&rec, 0xFF, sizeof(rec));
    encodeRecipe(sample(), rec);
    TEST_ASSERT_EQUAL_HEX32(0x1148F5C4, rec.crc);
}

void test_valid_record_with_impossible_values_is_corrected(void) {
    ReflowRecipe in = sample(), out = {};
    in.peakTemp = 900.0f;
    in.soakTemp = NAN;
    in.rampTimeSec = in.soakTimeSec = in.reflowTimeSec = in.holdTimeSec = 60000;
    in.heaterGains[1].kp = NAN;
    in.heaterGains[2].ki = -1.0f;
    in.heaterGains[3].kd = 1e9f;
    in.heaterGains[4].kp = 0.0f;
    in.coolingGains[0].kp = INFINITY;
    in.name[2] = 1;
    RecipeRecord rec;
    encodeRecipe(in, rec);
    TEST_ASSERT_TRUE(decodeRecipe(rec, sizeof(rec), out));
    TEST_ASSERT_TRUE(out.peakTemp == MAX_SETPOINT_C && out.soakTemp == MIN_SETPOINT_C);
    TEST_ASSERT_EQUAL_INT(MAX_RAMP_SEC, out.rampTimeSec);
    TEST_ASSERT_EQUAL_INT(MAX_SOAK_SEC, out.soakTimeSec);
    TEST_ASSERT_EQUAL_INT(MAX_REFLOW_SEC, out.reflowTimeSec);
    TEST_ASSERT_EQUAL_INT(MAX_HOLD_SEC, out.holdTimeSec);
    TEST_ASSERT_TRUE(out.heaterGains[0].kp == 4.0f);  // valid gains are kept
    for (int z = 1; z < PID_ZONES; z++)
        TEST_ASSERT_TRUE(out.heaterGains[z].kp == DEFAULT_KP);
    TEST_ASSERT_TRUE(out.coolingGains[0].kp == DEFAULT_COOLING_KP);
    TEST_ASSERT_EQUAL_STRING("Le?dFree", out.name);
}

void test_name_is_always_usable(void) {
    ReflowRecipe r = sample();
    memset(r.name, 'x', sizeof(r.name));
    sanitizeRecipe(r);
    TEST_ASSERT_EQUAL_INT(MAX_RECIPE_NAME_LEN - 1, strlen(r.name));
    r.name[0] = 0;
    sanitizeRecipe(r);
    TEST_ASSERT_EQUAL_STRING("Recipe", r.name);
}

void test_settings_are_limited(void) {
    SystemSettings s = {false, NAN, -500.0f, 0};
    sanitizeSettings(s);
    TEST_ASSERT_TRUE(s.tc1Offset == 0.0f && s.tc2Offset == 0.0f);
    TEST_ASSERT_EQUAL_INT(MIN_BAKE_LIMIT_MIN, s.maxBakeMin);
    s = {false, MAX_TC_OFFSET_C, MAX_TC_OFFSET_C + 0.5f, 60};
    sanitizeSettings(s);
    TEST_ASSERT_TRUE(s.tc1Offset == MAX_TC_OFFSET_C && s.tc2Offset == 0.0f);
    TEST_ASSERT_EQUAL_INT(60, s.maxBakeMin);
    s = {false, 1.5f, -2.5f, 60000};
    sanitizeSettings(s);
    TEST_ASSERT_TRUE(s.tc1Offset == 1.5f && s.tc2Offset == -2.5f);
    TEST_ASSERT_EQUAL_INT(MAX_BAKE_LIMIT_MIN, s.maxBakeMin);
}

// --- Graph data ---
void test_history_keeps_the_latest_values(void) {
    TempHistory h;
    for (int i = 0; i < 1000; i++) {
        h.push((float)i);
        TEST_ASSERT_TRUE(h.data()[h.count() - 1] == (float)i);
    }
    TEST_ASSERT_EQUAL_INT(TempHistory::CAPACITY, h.count());
    TEST_ASSERT_TRUE(h.data()[0] == 1000.0f - TempHistory::CAPACITY);
    h.clear();
    TEST_ASSERT_EQUAL_INT(0, h.count());
}

void test_gains_at_their_limits_are_kept(void) {
    ReflowRecipe r = sample();
    r.heaterGains[0] = {FINE_TUNE_KP_MAX, FINE_TUNE_KI_MAX, FINE_TUNE_KD_MAX};
    r.heaterGains[1] = {FINE_TUNE_KP_MIN, FINE_TUNE_KI_MIN, FINE_TUNE_KD_MIN};
    r.coolingGains[0] = {0.0f, 0.0f, 0.0f};  // fan not used
    sanitizeRecipe(r);
    TEST_ASSERT_TRUE(r.heaterGains[0].kp == FINE_TUNE_KP_MAX);
    TEST_ASSERT_TRUE(r.heaterGains[1].kp == FINE_TUNE_KP_MIN);
    TEST_ASSERT_TRUE(r.coolingGains[0].kp == 0.0f);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_recipe_survives_saving);
    RUN_TEST(test_any_damaged_byte_is_detected);
    RUN_TEST(test_record_layout_is_fixed);
    RUN_TEST(test_valid_record_with_impossible_values_is_corrected);
    RUN_TEST(test_name_is_always_usable);
    RUN_TEST(test_settings_are_limited);
    RUN_TEST(test_history_keeps_the_latest_values);
    RUN_TEST(test_gains_at_their_limits_are_kept);
    return UNITY_END();
}
