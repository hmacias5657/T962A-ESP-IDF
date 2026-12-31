#include "RecipeRecord.h"
#include "AITuner.h"
#include "ProfileEngine.h"
#include <algorithm>
#include <cmath>
#include <cstring>

static uint32_t crc32(const uint8_t* data, size_t length) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
    return ~crc;
}

static uint32_t recordCrc(const RecipeRecord& record) {
    return crc32(reinterpret_cast<const uint8_t*>(&record), offsetof(RecipeRecord, crc));
}

void encodeRecipe(const ReflowRecipe& recipe, RecipeRecord& record) {
    memset(&record, 0, sizeof(record));
    record.version = RECIPE_RECORD_VERSION;
    strncpy(record.name, recipe.name, sizeof(record.name) - 1);
    record.temps[0] = recipe.preheatTemp;
    record.temps[1] = recipe.soakTemp;
    record.temps[2] = recipe.peakTemp;
    record.times[0] = recipe.rampTimeSec;
    record.times[1] = recipe.soakTimeSec;
    record.times[2] = recipe.reflowTimeSec;
    record.times[3] = recipe.holdTimeSec;
    record.fineTune = recipe.fineTuneEnabled ? 1 : 0;
    record.tuneSeq = recipe.tuneSeq;
    for (int z = 0; z < PID_ZONES; z++) {
        const PidGains& h = recipe.heaterGains[z];
        const PidGains& c = recipe.coolingGains[z];
        record.heater[z][0] = h.kp;
        record.heater[z][1] = h.ki;
        record.heater[z][2] = h.kd;
        record.cooling[z][0] = c.kp;
        record.cooling[z][1] = c.ki;
        record.cooling[z][2] = c.kd;
    }
    record.crc = recordCrc(record);
}

bool decodeRecipe(const RecipeRecord& record, size_t length, ReflowRecipe& recipe) {
    if (length != sizeof(RecipeRecord) || record.version != RECIPE_RECORD_VERSION ||
        record.crc != recordCrc(record))
        return false;

    memcpy(recipe.name, record.name, sizeof(recipe.name));
    recipe.preheatTemp = record.temps[0];
    recipe.soakTemp = record.temps[1];
    recipe.peakTemp = record.temps[2];
    recipe.rampTimeSec = record.times[0];
    recipe.soakTimeSec = record.times[1];
    recipe.reflowTimeSec = record.times[2];
    recipe.holdTimeSec = record.times[3];
    recipe.fineTuneEnabled = record.fineTune != 0;
    recipe.tuneSeq = record.tuneSeq;
    for (int z = 0; z < PID_ZONES; z++) {
        recipe.heaterGains[z] = {record.heater[z][0], record.heater[z][1], record.heater[z][2]};
        recipe.coolingGains[z] = {record.cooling[z][0], record.cooling[z][1], record.cooling[z][2]};
    }
    sanitizeRecipe(recipe);
    return true;
}

static bool validGains(const PidGains& g) {
    // Written so that NaN is not valid
    return g.kp >= 0.0f && g.kp <= FINE_TUNE_KP_MAX && g.ki >= 0.0f && g.ki <= FINE_TUNE_KI_MAX &&
           g.kd >= 0.0f && g.kd <= FINE_TUNE_KD_MAX;
}

void sanitizeRecipe(ReflowRecipe& recipe) {
    recipe.name[MAX_RECIPE_NAME_LEN - 1] = '\0';
    for (char* c = recipe.name; *c; c++) {
        if (*c < ' ' || *c > '~')
            *c = '?';
    }
    if (recipe.name[0] == '\0')
        strcpy(recipe.name, "Recipe");

    clampRecipeTemps(recipe);
    recipe.rampTimeSec = std::min<uint16_t>(recipe.rampTimeSec, MAX_RAMP_SEC);
    recipe.soakTimeSec = std::min<uint16_t>(recipe.soakTimeSec, MAX_SOAK_SEC);
    recipe.reflowTimeSec = std::min<uint16_t>(recipe.reflowTimeSec, MAX_REFLOW_SEC);
    recipe.holdTimeSec = std::min<uint16_t>(recipe.holdTimeSec, MAX_HOLD_SEC);

    ReflowRecipe defaults = {};
    AITuner::setDefaultGains(defaults);
    for (int z = 0; z < PID_ZONES; z++) {
        if (!validGains(recipe.heaterGains[z]) || recipe.heaterGains[z].kp <= 0.0f)
            recipe.heaterGains[z] = defaults.heaterGains[z];
        if (!validGains(recipe.coolingGains[z]))
            recipe.coolingGains[z] = defaults.coolingGains[z];
    }
}

static float validOffset(float offset) {
    return fabsf(offset) <= MAX_TC_OFFSET_C ? offset : 0.0f; // also 0 for NaN
}

void sanitizeSettings(SystemSettings& settings) {
    settings.tc1Offset = validOffset(settings.tc1Offset);
    settings.tc2Offset = validOffset(settings.tc2Offset);
    settings.maxBakeMin = std::min<uint16_t>(
        std::max<uint16_t>(settings.maxBakeMin, MIN_BAKE_LIMIT_MIN), MAX_BAKE_LIMIT_MIN);
}
