#include "Storage.h"
#include "RecipeRecord.h"
#include "RecipeCalibration.h"
#include "AITuner.h"
#include "esp_log.h"
#include "nvs.h"
#include <cmath>
#include <stdio.h>
#include <stdlib.h>

static const char* TAG = "Storage";

// Recipes were stored as one value per key before version 1 of RecipeRecord. Soak time was not
// stored at all, and the gains had another scale, so these get default values.
static bool loadLegacyRecipe(nvs_handle_t nvs, int index, ReflowRecipe& recipe) {
    char key[16];
    int32_t val = 0;
    recipe = ReflowRecipe();

    size_t len = sizeof(recipe.name);
    snprintf(key, sizeof(key), "r%d_name", index);
    if (nvs_get_str(nvs, key, recipe.name, &len) != ESP_OK)
        return false;

    const struct {
        const char* name;
        float* value;
    } temps[] = {
        {"pre", &recipe.preheatTemp}, {"soak", &recipe.soakTemp}, {"peak", &recipe.peakTemp}};
    for (const auto& t : temps) {
        snprintf(key, sizeof(key), "r%d_%s", index, t.name);
        if (nvs_get_i32(nvs, key, &val) == ESP_OK)
            *t.value = val / 100.0f;
    }
    const struct {
        const char* name;
        uint16_t* value;
    } times[] = {{"ramp", &recipe.rampTimeSec},
                 {"refl", &recipe.reflowTimeSec},
                 {"hold", &recipe.holdTimeSec}};
    for (const auto& t : times) {
        snprintf(key, sizeof(key), "r%d_%s", index, t.name);
        if (nvs_get_i32(nvs, key, &val) == ESP_OK && val >= 0 && val <= UINT16_MAX)
            *t.value = (uint16_t)val;
    }
    recipe.soakTimeSec = DEFAULT_SOAK_SEC;
    AITuner::setDefaultGains(recipe);
    sanitizeRecipe(recipe);
    return true;
}

static void eraseLegacyRecipe(nvs_handle_t nvs, int index) {
    static const char* const NAMES[] = {"name", "pre",  "soak",   "peak",   "ramp",
                                        "refl", "hold", "tuneEn", "tuneSeq"};
    static const char* const GAINS[] = {"kp", "ki", "kd", "ckp", "cki", "ckd"};
    char key[16];
    for (const char* name : NAMES) {
        snprintf(key, sizeof(key), "r%d_%s", index, name);
        nvs_erase_key(nvs, key); // a missing key is fine
    }
    for (int z = 0; z < PID_ZONES; z++) {
        for (const char* gain : GAINS) {
            snprintf(key, sizeof(key), "r%d_z%d_%s", index, z, gain);
            nvs_erase_key(nvs, key);
        }
    }
}

static esp_err_t saveRecipe(nvs_handle_t nvs, int index, const ReflowRecipe& recipe) {
    char key[16];
    snprintf(key, sizeof(key), "rec%d", index);
    RecipeRecord record;
    encodeRecipe(recipe, record);
    return nvs_set_blob(nvs, key, &record, sizeof(record));
}

static const char* loadSettings(OvenData& data) {
    const char* message = nullptr;
    data.settings.maxBakeMin = 300;

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Cannot open settings: %s", esp_err_to_name(err));
        message = "Settings not loaded!";
        return message;
    }

    uint8_t useF = 0;
    nvs_get_u8(nvs, "useF", &useF);
    data.settings.useFahrenheit = useF != 0;

    int32_t tc1Off = 0, tc2Off = 0;
    nvs_get_i32(nvs, "tc1Off", &tc1Off);
    nvs_get_i32(nvs, "tc2Off", &tc2Off);
    data.settings.tc1Offset = tc1Off / 100.0f;
    data.settings.tc2Offset = tc2Off / 100.0f;

    int32_t maxBake = 300;
    nvs_get_i32(nvs, "maxBakeMin", &maxBake);
    data.settings.maxBakeMin = (maxBake > 0 && maxBake <= UINT16_MAX) ? (uint16_t)maxBake : 300;
    sanitizeSettings(data.settings);

    int32_t calibSeq = 0;
    nvs_get_i32(nvs, "calibSeq", &calibSeq);
    data.calibSeq = (uint32_t)calibSeq;

    int32_t stored = 0;
    nvs_get_i32(nvs, "recipeCount", &stored);
    if (stored > MAX_RECIPES)
        stored = MAX_RECIPES;

    data.recipeCount = 0;
    for (int r = 0; r < stored; r++) {
        ReflowRecipe& recipe = data.recipes[data.recipeCount];
        char key[16];
        snprintf(key, sizeof(key), "rec%d", r);
        RecipeRecord record = {};
        size_t len = sizeof(record);
        err = nvs_get_blob(nvs, key, &record, &len);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            // Convert one recipe at a time, and remove the old values only once the new record is
            // safely stored. There is not enough space for both versions of all recipes.
            if (!loadLegacyRecipe(nvs, r, recipe)) {
                ESP_LOGE(TAG, "Recipe %d is missing", r);
                message = "Damaged recipe removed";
                continue;
            }
            if (data.calibSeq > 0) {
                applyNewerCalibration(recipe, data.calib, data.calibSeq);
            }
            err = saveRecipe(nvs, r, recipe);
            if (err == ESP_OK)
                err = nvs_commit(nvs);
            if (err == ESP_OK) {
                eraseLegacyRecipe(nvs, r);
                nvs_commit(nvs);
                ESP_LOGI(TAG, "Converted recipe %d (%s)", r, recipe.name);
            } else {
                ESP_LOGE(TAG, "Cannot convert recipe %d: %s", r, esp_err_to_name(err));
                message = "Saving failed!";
            }
        } else if (err != ESP_OK || !decodeRecipe(record, len, recipe)) {
            // Left out of the list. The next save overwrites it.
            ESP_LOGE(TAG, "Recipe %d is damaged: %s", r, esp_err_to_name(err));
            message = "Damaged recipe removed";
            continue;
        }
        applyNewerCalibration(recipe, data.calib, data.calibSeq);
        data.recipeCount++;
    }

    nvs_close(nvs);
    return message;
}

const char* saveSettings(const OvenData& data) {
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        const auto keep = [&err](esp_err_t result) {
            if (err == ESP_OK)
                err = result;
        };
        keep(nvs_set_u8(nvs, "useF", data.settings.useFahrenheit ? 1 : 0));
        keep(nvs_set_i32(nvs, "tc1Off", (int32_t)lroundf(data.settings.tc1Offset * 100)));
        keep(nvs_set_i32(nvs, "tc2Off", (int32_t)lroundf(data.settings.tc2Offset * 100)));
        keep(nvs_set_i32(nvs, "maxBakeMin", data.settings.maxBakeMin));
        keep(nvs_set_i32(nvs, "calibSeq", (int32_t)data.calibSeq));
        for (int r = 0; r < data.recipeCount; r++)
            keep(saveRecipe(nvs, r, data.recipes[r]));
        // Last, so that the count never includes a recipe that was not stored
        if (err == ESP_OK)
            keep(nvs_set_i32(nvs, "recipeCount", data.recipeCount));
        keep(nvs_commit(nvs));
        if (err == ESP_OK) {
            // Remove what deleted recipes left behind. A missing key is fine.
            for (int r = data.recipeCount; r < MAX_RECIPES; r++) {
                char key[16];
                snprintf(key, sizeof(key), "rec%d", r);
                nvs_erase_key(nvs, key);
            }
            keep(nvs_commit(nvs));
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Saving failed: %s", esp_err_to_name(err));
        return "Saving failed!";
    }
    return nullptr;
}

static void loadCalibData(CalibData& calib) {
    calib = CalibData();
    nvs_handle_t nvs;
    if (nvs_open(NVS_CALIB_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK)
        return; // not calibrated yet

    // Out-of-range values count as not measured
    const auto readValue = [nvs](const char* key, int32_t maximum) -> int32_t {
        int32_t val = 0;
        if (nvs_get_i32(nvs, key, &val) != ESP_OK)
            return 0;
        val = abs(val); // cooling rates were negative in earlier versions
        return val <= maximum ? val : 0;
    };
    for (int z = 0; z < PID_ZONES; z++) {
        char key[16];
        snprintf(key, sizeof(key), "z%d_rate", z);
        calib.heatRate[z] = readValue(key, 20000) / 1000.0f;
        snprintf(key, sizeof(key), "z%d_crate", z);
        calib.coolRate[z] = readValue(key, 20000) / 1000.0f;
    }
    calib.heatDeadTimeMs = (uint32_t)readValue("heatDTms", 300000);
    calib.coolDeadTimeMs = (uint32_t)readValue("coolDTms", 300000);
    nvs_close(nvs);
}

const char* saveCalibration(const CalibData& calib) {
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_CALIB_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        const auto keep = [&err](esp_err_t result) {
            if (err == ESP_OK)
                err = result;
        };
        for (int z = 0; z < PID_ZONES; z++) {
            char key[16];
            snprintf(key, sizeof(key), "z%d_rate", z);
            keep(nvs_set_i32(nvs, key, (int32_t)lroundf(calib.heatRate[z] * 1000)));
            snprintf(key, sizeof(key), "z%d_crate", z);
            keep(nvs_set_i32(nvs, key, (int32_t)lroundf(calib.coolRate[z] * 1000)));
        }
        keep(nvs_set_i32(nvs, "heatDTms", (int32_t)calib.heatDeadTimeMs));
        keep(nvs_set_i32(nvs, "coolDTms", (int32_t)calib.coolDeadTimeMs));
        keep(nvs_commit(nvs));
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Saving the calibration failed: %s", esp_err_to_name(err));
        return "Saving failed!";
    }
    return nullptr;
}

const char* loadData(OvenData& data) {
    // Calibration first, because loading the recipes may need it
    loadCalibData(data.calib);
    return loadSettings(data);
}
