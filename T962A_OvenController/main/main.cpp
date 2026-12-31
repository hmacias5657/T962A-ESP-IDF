#include <stdio.h>
#include <string.h>
#include <cmath>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"
#include "esp_system.h"
#include "esp_task_wdt.h"

#include "Config.h"
#include "SharedData.h"
#include "BresenhamPID.h"
#include "TemperatureReader.h"
#include "SafetyMonitor.h"
#include "ProfileEngine.h"
#include "RecipeRecord.h"
#include "RecipeList.h"
#include "TempHistory.h"
#include "AITuner.h"
#include "DisplayRenderer.h"
#include "ButtonDebouncer.h"
#include "Buzzer.h"

static const char* TAG = "OvenCtrl";

// Global objects
static BresenhamPID g_pid;
static TemperatureReader g_tempReader;
static SafetyMonitor g_safety;
static ProfileEngine g_profile;
static AITuner g_tuner;
static DisplayRenderer g_display;
static ButtonDebouncer g_buttons;
static Buzzer g_buzzer;

// Shared state
static ThermalTelemetry g_telemetry;
static SystemSettings g_settings;
static ReflowRecipe g_recipes[MAX_RECIPES];
static int32_t g_recipeCount = 0;
static SystemState g_systemState = STATE_MENU;
static volatile StopReason g_stopReason = STOP_NONE; // shown on the stop screen
static MenuScreen g_menuScreen = MENU_MAIN;
static TempHistory g_tempHistory;
static TemperatureData g_lastTemps;              // latest sample, for the stop screen
static volatile bool g_stopRequested = false;    // set by the UI to end a run normally
static const char* volatile g_message = nullptr; // problem to show in the menu, set by any task
static uint32_t g_calibSeq = 0;

// Navigation state
static int s_menuCursor = 0;
static int s_recipeCursor = 0;
static int s_recipeField = 0;
static int s_editIndex = -1; // recipe being changed, or -1 for a new one
static int s_actionCursor = 0;
static int s_namePosition = 0;
static int s_offsetField = 0;
static int s_settingsField = 0;
static int s_bakeField = 0;
static int s_listAction = 0;
static ReflowRecipe s_editRecipe = ReflowRecipe();
static BakeSettings s_editBake = BakeSettings();
static bool s_showPlot = false;

// Calibration test state
static int s_calibMenuCursor = 0;
static CalibrationTest s_calibTest;
static CalibData g_calib; // results in use; replaced only when a new calibration is saved
static ReflowRecipe s_calibRecipe;
static int s_calibOldRamp = 0;
static int s_calibNewRamp = 0;
static int s_calibOldReflow = 0;
static int s_calibNewReflow = 0;

// Calibration info screen state
static int s_calibInfoRecipeIdx = 0;
static int s_calibInfoPage = 0;

// Inter-task communication
static QueueHandle_t g_telemetryQueue = NULL;

// Zone fine-tuning tracking
static ZoneMetrics g_zoneMetrics;
static ReflowRecipe s_tunedRecipe; // gains adjusted during the run, kept only if it completes
static int s_runRecipeIdx = -1;    // recipe being run, or -1 for a bake
static ReflowStage g_prevStage = STAGE_IDLE;
static int g_prevZone = -1;

static void applyCalibOverrideToRecipe(ReflowRecipe& recipe) {
    AITuner::applyCalibration(recipe, g_calib);
    recipe.tuneSeq = g_calibSeq;
}

static void ensureRecipeGainsFromCalib(ReflowRecipe& recipe) {
    if (recipe.tuneSeq < g_calibSeq) {
        applyCalibOverrideToRecipe(recipe);
    }
}

// NVS helpers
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

static void loadSettings() {
    g_settings.maxBakeMin = 300;

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Cannot open settings: %s", esp_err_to_name(err));
        g_message = "Settings not loaded!";
        return;
    }

    uint8_t useF = 0;
    nvs_get_u8(nvs, "useF", &useF);
    g_settings.useFahrenheit = useF != 0;

    int32_t tc1Off = 0, tc2Off = 0;
    nvs_get_i32(nvs, "tc1Off", &tc1Off);
    nvs_get_i32(nvs, "tc2Off", &tc2Off);
    g_settings.tc1Offset = tc1Off / 100.0f;
    g_settings.tc2Offset = tc2Off / 100.0f;

    int32_t maxBake = 300;
    nvs_get_i32(nvs, "maxBakeMin", &maxBake);
    g_settings.maxBakeMin = (maxBake > 0 && maxBake <= UINT16_MAX) ? (uint16_t)maxBake : 300;
    sanitizeSettings(g_settings);

    int32_t calibSeq = 0;
    nvs_get_i32(nvs, "calibSeq", &calibSeq);
    g_calibSeq = (uint32_t)calibSeq;

    int32_t stored = 0;
    nvs_get_i32(nvs, "recipeCount", &stored);
    if (stored > MAX_RECIPES)
        stored = MAX_RECIPES;

    g_recipeCount = 0;
    for (int r = 0; r < stored; r++) {
        ReflowRecipe& recipe = g_recipes[g_recipeCount];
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
                g_message = "Damaged recipe removed";
                continue;
            }
            if (g_calibSeq > 0) {
                AITuner::applyCalibration(recipe, g_calib);
                recipe.tuneSeq = g_calibSeq;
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
                g_message = "Saving failed!";
            }
        } else if (err != ESP_OK || !decodeRecipe(record, len, recipe)) {
            // Left out of the list. The next save overwrites it.
            ESP_LOGE(TAG, "Recipe %d is damaged: %s", r, esp_err_to_name(err));
            g_message = "Damaged recipe removed";
            continue;
        }
        ensureRecipeGainsFromCalib(recipe);
        g_recipeCount++;
    }

    nvs_close(nvs);
}

// Shows a message in the menu if anything could not be stored
static void saveSettings() {
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        const auto keep = [&err](esp_err_t result) {
            if (err == ESP_OK)
                err = result;
        };
        keep(nvs_set_u8(nvs, "useF", g_settings.useFahrenheit ? 1 : 0));
        keep(nvs_set_i32(nvs, "tc1Off", (int32_t)lroundf(g_settings.tc1Offset * 100)));
        keep(nvs_set_i32(nvs, "tc2Off", (int32_t)lroundf(g_settings.tc2Offset * 100)));
        keep(nvs_set_i32(nvs, "maxBakeMin", g_settings.maxBakeMin));
        keep(nvs_set_i32(nvs, "calibSeq", (int32_t)g_calibSeq));
        for (int r = 0; r < g_recipeCount; r++)
            keep(saveRecipe(nvs, r, g_recipes[r]));
        // Last, so that the count never includes a recipe that was not stored
        if (err == ESP_OK)
            keep(nvs_set_i32(nvs, "recipeCount", g_recipeCount));
        keep(nvs_commit(nvs));
        if (err == ESP_OK) {
            // Remove what deleted recipes left behind. A missing key is fine.
            for (int r = g_recipeCount; r < MAX_RECIPES; r++) {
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
        g_message = "Saving failed!";
    }
}

// Calibration test helpers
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

static void saveCalibData(const CalibData& calib) {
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
        g_message = "Saving failed!";
    }
}

static void adjustRecipeRampReflow(const ReflowRecipe& recipe, const float* heatRates,
                                   int& outNewRamp, int& outNewReflow) {
    outNewRamp = recipe.rampTimeSec;
    outNewReflow = recipe.reflowTimeSec;
    float soak = recipe.soakTemp;
    float peak = recipe.peakTemp;
    float ambient = 25.0f;
    int rampZone = tempBand(ProfileEngine::rampTarget(recipe));
    int soakZone = tempBand(soak);
    int peakZone = tempBand(peak);

    float rampSum = 0.0f;
    int rampCnt = 0;
    for (int z = 0; z <= rampZone && z < PID_ZONES; z++) {
        if (heatRates[z] > 0.0f) {
            rampSum += heatRates[z];
            rampCnt++;
        }
    }
    if (rampCnt > 0) {
        float avg = rampSum / rampCnt;
        float range = ProfileEngine::rampTarget(recipe) - ambient;
        if (range > 0.0f && avg > 0.0f) {
            outNewRamp = (int)(range / avg * CALIB_SAFETY_MARGIN + 0.5f);
            if (outNewRamp < 5)
                outNewRamp = 5;
        }
    }

    float reflSum = 0.0f;
    int reflCnt = 0;
    for (int z = soakZone; z <= peakZone && z < PID_ZONES; z++) {
        if (heatRates[z] > 0.0f) {
            reflSum += heatRates[z];
            reflCnt++;
        }
    }
    if (reflCnt > 0) {
        float avg = reflSum / reflCnt;
        float range = peak - soak;
        if (range > 0.0f && avg > 0.0f) {
            outNewReflow = (int)(range / avg * CALIB_SAFETY_MARGIN + 0.5f);
            if (outNewReflow < 5)
                outNewReflow = 5;
        }
    }
}

static void applyCalibToAllRecipes(const float* heatRates) {
    int appliedCount = 0;
    for (int i = 0; i < g_recipeCount; i++) {
        int newRamp, newReflow;
        adjustRecipeRampReflow(g_recipes[i], heatRates, newRamp, newReflow);
        g_recipes[i].rampTimeSec = (uint16_t)newRamp;
        g_recipes[i].reflowTimeSec = (uint16_t)newReflow;
        applyCalibOverrideToRecipe(g_recipes[i]);
        sanitizeRecipe(g_recipes[i]);
        appliedCount++;
    }
    if (appliedCount > 0) {
        ESP_LOGI(TAG, "Calibrated %d recipes (seq=%lu)", appliedCount, (unsigned long)g_calibSeq);
    }
}

// Turns everything off until the user acknowledges it
static void stopWithReason(StopReason reason, const TemperatureData& temps) {
    g_pid.emergencyStop();
    g_stopReason = reason;
    g_buzzer.play(BUZZER_ESTOP_ALARM);
    g_systemState = STATE_ESTOP;
    ESP_LOGE(TAG, "Stopped: %s, max=%.1f avg=%.1f delta=%.1f", stopReasonText(reason),
             temps.maxTemp, temps.avg, temps.delta);
}

// One control step of a calibration test
static void calibStep(const TemperatureData& temps) {
    s_calibTest.step(temps.avg, (uint32_t)(esp_timer_get_time() / 1000));

    const bool done = s_calibTest.isDone();
    const bool cooling = s_calibTest.isCooling();
    if (done) {
        g_pid.reset();
    } else if (cooling) {
        g_pid.setRawCoolingPower(1.0f);
    } else {
        g_pid.setRawHeaterPower(1.0f);
    }

    g_telemetry.elapsedSec = s_calibTest.elapsedSec();
    g_telemetry.stage = done ? STAGE_COMPLETE : cooling ? STAGE_COOLDOWN : STAGE_PREHEAT;
    g_telemetry.heaterPower = (done || cooling) ? 0.0f : 1.0f;
    g_telemetry.coolingPower = cooling ? 1.0f : 0.0f;
    g_telemetry.setpoint = s_calibRecipe.peakTemp;
    g_telemetry.actualTemp = temps.avg;

    g_tempHistory.push(temps.avg);
    if (g_telemetryQueue) {
        xQueueOverwrite(g_telemetryQueue, &g_telemetry);
    }

    if (done) {
        s_calibOldRamp = s_calibRecipe.rampTimeSec;
        s_calibOldReflow = s_calibRecipe.reflowTimeSec;
        adjustRecipeRampReflow(s_calibRecipe, s_calibTest.data().heatRate, s_calibNewRamp,
                               s_calibNewReflow);
        g_buzzer.play(BUZZER_CYCLE_COMPLETE);
        g_menuScreen = MENU_CALIB_RESULTS;
        g_systemState = STATE_MENU;
        ESP_LOGI(TAG, "Calib done: ramp %d->%d reflow %d->%d", s_calibOldRamp, s_calibNewRamp,
                 s_calibOldReflow, s_calibNewReflow);
    }
}

// Starts a reflow or bake run. This is the only place that does, so that every run begins with the
// same state. Called by the UI task; the control task leaves this data alone until the state
// changes.
static void startRun(const ReflowRecipe& recipe, SystemState state, int recipeIdx) {
    s_runRecipeIdx = recipeIdx;
    s_tunedRecipe = recipe;
    g_profile.loadRecipe(recipe);
    g_pid.reset();
    g_tempReader.resetFilters();
    g_telemetry = ThermalTelemetry();
    g_tempHistory.clear();
    g_prevStage = STAGE_IDLE;
    g_prevZone = -1;
    g_tuner.resetMetrics(g_zoneMetrics);
    if (g_telemetryQueue) {
        xQueueOverwrite(g_telemetryQueue, &g_telemetry);
    }
    g_stopRequested = false;
    g_profile.start(esp_timer_get_time(),
                    state == STATE_BAKING ? BAKE_MAX_WAIT_SEC : REFLOW_MAX_WAIT_SEC);
    g_systemState = state; // last, because the control task takes over from here
}

// One control step of a reflow or bake run
static void runStep(const TemperatureData& temps) {
    if (g_stopRequested) {
        g_profile.abort();
    }
    g_profile.update(esp_timer_get_time(), temps.avg);
    if (g_profile.waitedTooLong()) {
        stopWithReason(STOP_TOO_SLOW, temps);
        return;
    }
    g_telemetry.elapsedSec = g_profile.elapsedSec();
    g_telemetry.waiting = g_profile.isWaiting();
    float setpoint = g_profile.getSetpoint(g_telemetry.elapsedSec);
    g_telemetry.setpoint = setpoint;
    g_pid.setSetpoint(setpoint);

    ReflowStage curStage = g_profile.currentStage(temps.avg);
    g_telemetry.stage = curStage;

    int zone = g_tuner.selectZone(curStage);
    const ReflowRecipe* recipe = g_profile.getRecipe();
    if (recipe) {
        PidGains hg = recipe->heaterGains[zone];
        PidGains cg = recipe->coolingGains[zone];
        g_pid.setGains(hg);
        g_pid.setCoolingGains(cg);
    }

    // Zone transition handling
    // The integral is kept: it holds the power that the oven needs at this temperature
    if (zone != g_prevZone) {
        // Judge the completed stage. Cooldown does not use the heater, so there is nothing to tune.
        if (g_prevZone >= 0 && g_prevStage != STAGE_COOLDOWN && s_tunedRecipe.fineTuneEnabled) {
            PidGains& g = s_tunedRecipe.heaterGains[g_prevZone];
            g_tuner.fineTuneZone(g_zoneMetrics, g);
            ESP_LOGI(TAG, "Zone %d fine-tuned: kp=%.2f ki=%.3f kd=%.2f", g_prevZone, g.kp, g.ki,
                     g.kd);
        }
        g_tuner.resetMetrics(g_zoneMetrics);
        g_prevStage = curStage;
        g_prevZone = zone;
    }

    float dt = g_pid.getPidIntervalMs() / 1000.0f;
    // While waiting, the heater is at its limit, which says nothing about the gains
    if (!g_telemetry.waiting)
        g_tuner.updateMetrics(g_zoneMetrics, temps.avg, setpoint);

    const float rampRate =
        g_telemetry.waiting ? 0.0f : g_profile.getRampRate(g_telemetry.elapsedSec);
    g_pid.setFeedforward(AITuner::feedforward(g_calib, rampRate, setpoint));

    // Heater off during cooldown; the fan follows the falling setpoint
    if (curStage == STAGE_COOLDOWN) {
        g_pid.setFeedforward(0.0f);
        g_pid.compute(temps.avg, dt, false, true);
        g_telemetry.heaterPower = 0.0f;
        g_telemetry.coolingPower = g_pid.getCoolingOutput();
    } else {
        // An oven that is still warm at the start waits for the ramp instead of being cooled
        g_pid.compute(temps.avg, dt, true, curStage != STAGE_PREHEAT);
        g_telemetry.heaterPower = g_pid.getOutput();
        g_telemetry.coolingPower = g_pid.getCoolingOutput();
    }

    g_telemetry.actualTemp = temps.avg;

    if (g_telemetry.stage == STAGE_COMPLETE) {
        g_pid.reset(); // first, because saving takes a while
        if (s_tunedRecipe.fineTuneEnabled && s_runRecipeIdx >= 0 && !g_profile.wasAborted()) {
            ReflowRecipe& source = g_recipes[s_runRecipeIdx];
            for (int z = 0; z < PID_ZONES; z++)
                source.heaterGains[z] = s_tunedRecipe.heaterGains[z];
            source.tuneSeq = g_calibSeq;
            saveSettings();
            ESP_LOGI(TAG, "Fine-tuned gains saved to %s", source.name);
        }
        g_buzzer.play(BUZZER_CYCLE_COMPLETE);
        g_systemState = STATE_MENU;
        g_prevStage = STAGE_IDLE;
        g_prevZone = -1;
    }

    g_tempHistory.push(temps.avg);

    if (g_telemetryQueue) {
        xQueueOverwrite(g_telemetryQueue, &g_telemetry);
    }
}

// Works even if a local sdkconfig predates the watchdog settings in sdkconfig.defaults
static void initWatchdog() {
    esp_task_wdt_config_t cfg = {};
    cfg.timeout_ms = WATCHDOG_TIMEOUT_MS;
    cfg.idle_core_mask = (1 << 0) | (1 << 1);
    cfg.trigger_panic = true;
    esp_err_t err = esp_task_wdt_reconfigure(&cfg);
    if (err == ESP_ERR_INVALID_STATE)
        err = esp_task_wdt_init(&cfg);
    ESP_ERROR_CHECK(err);
}

// True if the previous run of the firmware ended in a crash or a watchdog reset
static bool restartedAfterFailure() {
    switch (esp_reset_reason()) {
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:
            return true;
        default:
            return false;
    }
}

// Waits for the next period. After an overrun it still waits one tick and restarts the schedule,
// because a task that never blocks would starve the idle task and trigger the watchdog.
static void waitForPeriod(TickType_t& lastWake, TickType_t period) {
    if (xTaskDelayUntil(&lastWake, period) == pdFALSE) {
        vTaskDelay(1);
        lastWake = xTaskGetTickCount();
    }
}

// Core 0 task: samples and checks the temperatures in every state, and runs one control step per
// PID interval (~2.0-2.6s) while a run or calibration test is active. Only this task uses I2C.
static void controlTask(void* pvParameters) {
    (void)pvParameters;
    TickType_t lastWake = xTaskGetTickCount();
    g_prevStage = STAGE_IDLE;
    g_prevZone = -1;
    uint32_t sample = 0; // position within the PID interval
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    while (1) {
        esp_task_wdt_reset();
        const SystemState state = g_systemState;
        const bool active =
            state == STATE_RUNNING || state == STATE_BAKING || state == STATE_CALIB_TEST;

        TemperatureData temps = g_tempReader.readSensors();
        g_lastTemps = temps;

        SafetyInputs in = {};
        in.active = active;
        in.nowMs = (uint32_t)(esp_timer_get_time() / 1000);
        in.heaterDuty = g_pid.getHeaterDuty();
        in.mainsPulses = g_pid.getZeroCrossCount();
        const StopReason reason = g_safety.update(temps, in);

        // Also reports a more serious problem found while already stopped, such as a heater that
        // stays on after the E-STOP.
        if (reason != STOP_NONE && (!g_pid.isEstopped() || reason > g_stopReason)) {
            stopWithReason(reason, temps);
        }

        if (!active || g_pid.isEstopped()) {
            // Also corrects a duty written while the UI was stopping a test.
            g_pid.outputsOff();
            sample = 0;
        } else {
            if (sample == 0) {
                g_telemetry.temps = temps;
                if (state == STATE_CALIB_TEST)
                    calibStep(temps);
                else
                    runStep(temps);
            }
            sample = (sample + 1) % SAMPLES_PER_PID_INTERVAL;
        }

        // Split the interval so that the rounded sample periods add up to exactly one interval
        const uint32_t total = pdMS_TO_TICKS(g_pid.getPidIntervalMs());
        const uint32_t n = SAMPLES_PER_PID_INTERVAL;
        waitForPeriod(lastWake, total * (sample + 1) / n - total * sample / n);
    }
}

// Core 1 task: UI refresh (~30ms period)
static void uiTask(void* pvParameters) {
    (void)pvParameters;
    TickType_t lastWake = xTaskGetTickCount();
    ThermalTelemetry localTelemetry = {};
    SystemState prevState = STATE_MENU;
    int messagePasses = 0; // remaining UI passes to show a message in the menu
    const char* message = "";
    int stopConfirmPasses = 0;             // time left to press S again to end a run
    static const int MESSAGE_PASSES = 100; // ~3 s

    // Fields per menu:
    // Recipe edit: 0=preheat, 1=soak, 2=peak, 3=ramp, 4=soakTime, 5=reflow, 6=hold, 7=fineTune
    static const int RECIPE_FIELD_COUNT = 8;

    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    while (1) {
        esp_task_wdt_reset();
        g_buttons.update();
        g_buzzer.update();

        if (g_buttons.isPressed(PIN_ESTOP)) {
            g_pid.emergencyStop();
            if (g_stopReason < STOP_BUTTON)
                g_stopReason = STOP_BUTTON;
            g_buzzer.play(BUZZER_ESTOP_ALARM);
            g_buttons.clearPress(PIN_ESTOP);
        }

        // The latch decides the state, whichever task triggered it. The control task may
        // overwrite g_systemState if a run finishes at the same moment.
        if (g_pid.isEstopped()) {
            g_systemState = STATE_ESTOP;
            g_menuScreen = MENU_MAIN;
        }

        // Keys without a function in the previous state stay queued. Drop them, so that an S
        // press made during a run cannot acknowledge a stop or start another run. Use one copy
        // of the state for this whole pass, because the control task can change it at any time.
        const SystemState state = g_systemState;
        if (state != prevState) {
            g_buttons.clearAllPresses();
            prevState = state;
            stopConfirmPasses = 0;
        }

        if (g_telemetryQueue) {
            xQueuePeek(g_telemetryQueue, &localTelemetry, 0);
        }

        g_display.setUseFahrenheit(g_settings.useFahrenheit);

        const char* const blockedBy = g_safety.startBlockedBy(); // nullptr if a run can start

        switch (state) {
            case STATE_MENU:
                s_showPlot = false;
                if (g_message) {
                    message = g_message;
                    g_message = nullptr;
                    messagePasses = MESSAGE_PASSES;
                }
                if (messagePasses > 0) {
                    messagePasses--;
                    g_buttons.clearAllPresses();
                    g_display.renderMessage(message);
                    break;
                }
                switch (g_menuScreen) {
                    case MENU_MAIN: {
                        const int MENU_ITEM_COUNT = 6;
                        if (g_buttons.isPressed(PIN_BTN_F1_UP)) {
                            s_menuCursor =
                                (s_menuCursor > 0) ? s_menuCursor - 1 : MENU_ITEM_COUNT - 1;
                            g_buttons.clearPress(PIN_BTN_F1_UP);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN)) {
                            s_menuCursor =
                                (s_menuCursor < MENU_ITEM_COUNT - 1) ? s_menuCursor + 1 : 0;
                            g_buttons.clearPress(PIN_BTN_F2_DOWN);
                        }
                        if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            g_buttons.clearPress(PIN_BTN_S_SELECT);
                            switch (s_menuCursor) {
                                case 0:
                                    if (g_recipeCount > 0) {
                                        g_menuScreen = MENU_RECIPE_LIST;
                                        s_recipeCursor = 0;
                                        s_listAction = 0;
                                    }
                                    break;
                                case 1: {
                                    if (g_recipeCount >= MAX_RECIPES) {
                                        g_message = "Recipe list full!";
                                        break;
                                    }
                                    ReflowRecipe r = ReflowRecipe();
                                    makeNewRecipeName(g_recipes, g_recipeCount, r.name);
                                    r.preheatTemp = 150.0f;
                                    r.soakTemp = 180.0f;
                                    r.peakTemp = 220.0f;
                                    r.rampTimeSec = 90;
                                    r.soakTimeSec = 60;
                                    r.reflowTimeSec = 45;
                                    r.holdTimeSec = 10;
                                    r.fineTuneEnabled = false;
                                    r.tuneSeq = g_calibSeq;
                                    AITuner::setDefaultGains(r);
                                    ensureRecipeGainsFromCalib(r);
                                    s_editRecipe = r;
                                    s_editIndex = -1;
                                    s_recipeField = 0;
                                    g_menuScreen = MENU_RECIPE_EDIT;
                                    break;
                                }
                                case 2:
                                    if (g_recipeCount > 0) {
                                        g_menuScreen = MENU_RECIPE_LIST;
                                        s_recipeCursor = 0;
                                        s_listAction = 1;
                                    }
                                    break;
                                case 3:
                                    s_editBake = BakeSettings();
                                    s_editBake.temperature = 100;
                                    s_editBake.durationMin =
                                        g_settings.maxBakeMin < 30 ? g_settings.maxBakeMin : 30;
                                    s_bakeField = 0;
                                    g_menuScreen = MENU_BAKE_SETUP;
                                    break;
                                case 4:
                                    s_settingsField = 0;
                                    g_menuScreen = MENU_SETTINGS;
                                    break;
                                case 5:
                                    s_calibMenuCursor = 0;
                                    g_menuScreen = MENU_CALIB_SUBMENU;
                                    break;
                            }
                        }
                        g_display.renderMainMenu(s_menuCursor);
                        break;
                    }
                    case MENU_RECIPE_LIST:
                        if (g_buttons.isPressed(PIN_BTN_F1_UP)) {
                            s_recipeCursor =
                                (s_recipeCursor > 0) ? s_recipeCursor - 1 : g_recipeCount - 1;
                            g_buttons.clearPress(PIN_BTN_F1_UP);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN)) {
                            s_recipeCursor =
                                (s_recipeCursor < g_recipeCount - 1) ? s_recipeCursor + 1 : 0;
                            g_buttons.clearPress(PIN_BTN_F2_DOWN);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_menuScreen = MENU_MAIN;
                            g_buttons.clearPress(PIN_BTN_F3_LEFT);
                        }
                        if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            g_buttons.clearPress(PIN_BTN_S_SELECT);
                            if (g_recipeCount > 0 && s_recipeCursor < g_recipeCount) {
                                if (s_listAction == 0 && blockedBy) {
                                    g_message = blockedBy;
                                } else if (s_listAction == 0) {
                                    startRun(g_recipes[s_recipeCursor], STATE_RUNNING,
                                             s_recipeCursor);
                                } else {
                                    s_editIndex = s_recipeCursor;
                                    s_actionCursor = 0;
                                    g_menuScreen = MENU_RECIPE_ACTIONS;
                                }
                            }
                        }
                        g_display.renderRecipeList(g_recipes, g_recipeCount, s_recipeCursor);
                        break;
                    case MENU_RECIPE_ACTIONS:
                        if (g_buttons.isPressed(PIN_BTN_F1_UP))
                            s_actionCursor = (s_actionCursor + 2) % 3;
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN))
                            s_actionCursor = (s_actionCursor + 1) % 3;
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_menuScreen = MENU_RECIPE_LIST;
                        } else if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            s_editRecipe = g_recipes[s_editIndex];
                            if (s_actionCursor == 0) {
                                s_recipeField = 0;
                                g_menuScreen = MENU_RECIPE_EDIT;
                            } else if (s_actionCursor == 1) {
                                padName(s_editRecipe.name);
                                s_namePosition = 0;
                                g_menuScreen = MENU_RECIPE_RENAME;
                            } else {
                                g_menuScreen = MENU_RECIPE_DELETE;
                            }
                        }
                        g_buttons.clearAllPresses();
                        g_display.renderRecipeActions(g_recipes[s_editIndex].name, s_actionCursor);
                        break;
                    case MENU_RECIPE_RENAME: {
                        char& letter = s_editRecipe.name[s_namePosition];
                        if (g_buttons.isPressed(PIN_BTN_F1_UP))
                            letter = stepNameChar(letter, 1);
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN))
                            letter = stepNameChar(letter, -1);
                        if (g_buttons.isPressed(PIN_BTN_F4_RIGHT))
                            s_namePosition = nextNamePosition(s_editRecipe.name, s_namePosition);
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_menuScreen = MENU_RECIPE_ACTIONS;
                        } else if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            const char* problem = renameRecipe(g_recipes, g_recipeCount,
                                                               s_editIndex, s_editRecipe.name);
                            if (problem) {
                                g_message = problem; // the editor stays open
                            } else {
                                saveSettings();
                                g_menuScreen = MENU_RECIPE_LIST;
                            }
                        }
                        g_buttons.clearAllPresses();
                        g_display.renderRename(s_editRecipe.name, s_namePosition);
                        break;
                    }
                    case MENU_RECIPE_DELETE:
                        g_display.renderDeleteRecipe(g_recipes[s_editIndex].name);
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_menuScreen = MENU_RECIPE_ACTIONS;
                        } else if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            if (removeRecipe(g_recipes, g_recipeCount, s_editIndex))
                                saveSettings();
                            s_recipeCursor = 0;
                            g_menuScreen = g_recipeCount > 0 ? MENU_RECIPE_LIST : MENU_MAIN;
                        }
                        g_buttons.clearAllPresses();
                        break;
                    case MENU_RECIPE_EDIT:
                        if (g_buttons.isPressed(PIN_BTN_F1_UP)) {
                            switch (s_recipeField) {
                                case 0:
                                    s_editRecipe.preheatTemp =
                                        fminf(s_editRecipe.preheatTemp + 5.0f, MAX_SETPOINT_C);
                                    break;
                                case 1:
                                    s_editRecipe.soakTemp =
                                        fminf(s_editRecipe.soakTemp + 5.0f, MAX_SETPOINT_C);
                                    break;
                                case 2:
                                    s_editRecipe.peakTemp =
                                        fminf(s_editRecipe.peakTemp + 5.0f, MAX_SETPOINT_C);
                                    break;
                                case 3:
                                    if (s_editRecipe.rampTimeSec < MAX_RAMP_SEC)
                                        s_editRecipe.rampTimeSec += 5;
                                    break;
                                case 4:
                                    if (s_editRecipe.soakTimeSec < MAX_SOAK_SEC)
                                        s_editRecipe.soakTimeSec += 5;
                                    break;
                                case 5:
                                    if (s_editRecipe.reflowTimeSec < MAX_REFLOW_SEC)
                                        s_editRecipe.reflowTimeSec += 5;
                                    break;
                                case 6:
                                    if (s_editRecipe.holdTimeSec < MAX_HOLD_SEC)
                                        s_editRecipe.holdTimeSec += 5;
                                    break;
                                case 7:
                                    s_editRecipe.fineTuneEnabled = !s_editRecipe.fineTuneEnabled;
                                    break;
                            }
                            g_buttons.clearPress(PIN_BTN_F1_UP);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN)) {
                            switch (s_recipeField) {
                                case 0:
                                    s_editRecipe.preheatTemp =
                                        fmaxf(s_editRecipe.preheatTemp - 5.0f, MIN_SETPOINT_C);
                                    break;
                                case 1:
                                    s_editRecipe.soakTemp =
                                        fmaxf(s_editRecipe.soakTemp - 5.0f, MIN_SETPOINT_C);
                                    break;
                                case 2:
                                    s_editRecipe.peakTemp =
                                        fmaxf(s_editRecipe.peakTemp - 5.0f, MIN_SETPOINT_C);
                                    break;
                                case 3:
                                    if (s_editRecipe.rampTimeSec >= 5)
                                        s_editRecipe.rampTimeSec -= 5;
                                    break;
                                case 4:
                                    if (s_editRecipe.soakTimeSec >= 5)
                                        s_editRecipe.soakTimeSec -= 5;
                                    break;
                                case 5:
                                    if (s_editRecipe.reflowTimeSec >= 5)
                                        s_editRecipe.reflowTimeSec -= 5;
                                    break;
                                case 6:
                                    if (s_editRecipe.holdTimeSec >= 5)
                                        s_editRecipe.holdTimeSec -= 5;
                                    break;
                                case 7:
                                    s_editRecipe.fineTuneEnabled = !s_editRecipe.fineTuneEnabled;
                                    break;
                            }
                            g_buttons.clearPress(PIN_BTN_F2_DOWN);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_menuScreen = MENU_MAIN;
                            g_buttons.clearPress(PIN_BTN_F3_LEFT);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F4_RIGHT)) {
                            s_recipeField =
                                (s_recipeField < RECIPE_FIELD_COUNT - 1) ? s_recipeField + 1 : 0;
                            g_buttons.clearPress(PIN_BTN_F4_RIGHT);
                        }
                        if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            g_buttons.clearPress(PIN_BTN_S_SELECT);
                            if (s_editIndex < 0 && g_recipeCount < MAX_RECIPES) {
                                s_editIndex = g_recipeCount;
                                g_recipeCount++;
                            }
                            if (s_editIndex >= 0) {
                                g_recipes[s_editIndex] = s_editRecipe;
                                saveSettings();
                            }
                            g_menuScreen = MENU_MAIN;
                        }
                        g_display.renderRecipeEdit(s_editRecipe, s_recipeField);
                        break;
                    case MENU_BAKE_SETUP:
                        if (g_buttons.isPressed(PIN_BTN_F1_UP)) {
                            if (s_bakeField == 0) {
                                s_editBake.temperature =
                                    (s_editBake.temperature < (int)MAX_SETPOINT_C)
                                        ? s_editBake.temperature + 5
                                        : (int)MAX_SETPOINT_C;
                            } else {
                                s_editBake.durationMin =
                                    (s_editBake.durationMin < g_settings.maxBakeMin)
                                        ? s_editBake.durationMin + 1
                                        : g_settings.maxBakeMin;
                            }
                            g_buttons.clearPress(PIN_BTN_F1_UP);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN)) {
                            if (s_bakeField == 0) {
                                s_editBake.temperature =
                                    (s_editBake.temperature > (int)MIN_SETPOINT_C)
                                        ? s_editBake.temperature - 5
                                        : (int)MIN_SETPOINT_C;
                            } else {
                                s_editBake.durationMin =
                                    (s_editBake.durationMin > 1) ? s_editBake.durationMin - 1 : 1;
                            }
                            g_buttons.clearPress(PIN_BTN_F2_DOWN);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_menuScreen = MENU_MAIN;
                            g_buttons.clearPress(PIN_BTN_F3_LEFT);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F4_RIGHT)) {
                            s_bakeField = (s_bakeField == 0) ? 1 : 0;
                            g_buttons.clearPress(PIN_BTN_F4_RIGHT);
                        }
                        if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            g_buttons.clearPress(PIN_BTN_S_SELECT);
                            if (blockedBy) {
                                g_message = blockedBy;
                                break;
                            }
                            ReflowRecipe bakeRecipe = ReflowRecipe();
                            snprintf(bakeRecipe.name, MAX_RECIPE_NAME_LEN, "Bake");
                            float temp = (float)s_editBake.temperature;
                            bakeRecipe.preheatTemp = temp;
                            bakeRecipe.soakTemp = temp;
                            bakeRecipe.peakTemp = temp;
                            bakeRecipe.rampTimeSec = 0;
                            bakeRecipe.soakTimeSec = 0;
                            bakeRecipe.reflowTimeSec = s_editBake.durationMin * 60;
                            bakeRecipe.holdTimeSec = 0;
                            bakeRecipe.fineTuneEnabled = false;
                            bakeRecipe.tuneSeq = g_calibSeq;
                            AITuner::setDefaultGains(bakeRecipe);
                            ensureRecipeGainsFromCalib(bakeRecipe);
                            startRun(bakeRecipe, STATE_BAKING, -1);
                        }
                        g_display.renderBakeSetup(s_editBake, s_bakeField);
                        break;
                    case MENU_SETTINGS: {
                        const bool up = g_buttons.isPressed(PIN_BTN_F1_UP);
                        const bool down = g_buttons.isPressed(PIN_BTN_F2_DOWN);
                        const bool select = g_buttons.isPressed(PIN_BTN_S_SELECT);
                        if (s_settingsField == 0) {
                            if (up || down || select)
                                g_settings.useFahrenheit = !g_settings.useFahrenheit;
                        } else {
                            int limit = g_settings.maxBakeMin + (up ? 5 : 0) - (down ? 5 : 0);
                            if (limit > MAX_BAKE_LIMIT_MIN)
                                limit = MAX_BAKE_LIMIT_MIN;
                            if (limit < MIN_BAKE_LIMIT_MIN)
                                limit = MIN_BAKE_LIMIT_MIN;
                            g_settings.maxBakeMin = (uint16_t)limit;
                        }
                        if (g_buttons.isPressed(PIN_BTN_F4_RIGHT))
                            s_settingsField = (s_settingsField + 1) % 2;
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            saveSettings();
                            g_menuScreen = MENU_MAIN;
                        }
                        g_buttons.clearAllPresses();
                        g_display.renderSettings(g_settings, s_settingsField);
                        break;
                    }
                    case MENU_CALIB_SUBMENU:
                        if (g_buttons.isPressed(PIN_BTN_F1_UP)) {
                            s_calibMenuCursor = (s_calibMenuCursor > 0) ? s_calibMenuCursor - 1 : 2;
                            g_buttons.clearPress(PIN_BTN_F1_UP);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN)) {
                            s_calibMenuCursor = (s_calibMenuCursor < 2) ? s_calibMenuCursor + 1 : 0;
                            g_buttons.clearPress(PIN_BTN_F2_DOWN);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_menuScreen = MENU_MAIN;
                            g_buttons.clearPress(PIN_BTN_F3_LEFT);
                        }
                        if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            g_buttons.clearPress(PIN_BTN_S_SELECT);
                            if (s_calibMenuCursor == 0) {
                                s_offsetField = 0;
                                g_menuScreen = MENU_CALIBRATION;
                            } else if (s_calibMenuCursor == 1) {
                                if (g_recipeCount > 0) {
                                    g_menuScreen = MENU_CALIB_RECIPE_LIST;
                                    s_recipeCursor = 0;
                                }
                            } else {
                                s_calibInfoRecipeIdx = 0;
                                s_calibInfoPage = 0;
                                g_menuScreen = MENU_CALIB_INFO;
                            }
                        }
                        g_display.renderCalibSubmenu(s_calibMenuCursor);
                        break;

                    case MENU_CALIBRATION: {
                        // Changes apply at once, so that the reading can be compared with a
                        // reference thermometer
                        float& offset =
                            s_offsetField == 0 ? g_settings.tc1Offset : g_settings.tc2Offset;
                        if (g_buttons.isPressed(PIN_BTN_F1_UP))
                            offset = fminf(offset + TC_OFFSET_STEP_C, MAX_TC_OFFSET_C);
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN))
                            offset = fmaxf(offset - TC_OFFSET_STEP_C, -MAX_TC_OFFSET_C);
                        if (g_buttons.isPressed(PIN_BTN_S_SELECT))
                            offset = 0.0f;
                        g_tempReader.setCalibrationOffset(s_offsetField, offset);
                        if (g_buttons.isPressed(PIN_BTN_F4_RIGHT))
                            s_offsetField = 1 - s_offsetField;
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            saveSettings();
                            g_menuScreen = MENU_CALIB_SUBMENU;
                        }
                        g_buttons.clearAllPresses();
                        g_display.renderOffsets(g_settings, g_lastTemps, s_offsetField);
                        break;
                    }

                    case MENU_CALIB_RECIPE_LIST:
                        if (g_buttons.isPressed(PIN_BTN_F1_UP)) {
                            s_recipeCursor =
                                (s_recipeCursor > 0) ? s_recipeCursor - 1 : g_recipeCount - 1;
                            g_buttons.clearPress(PIN_BTN_F1_UP);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN)) {
                            s_recipeCursor =
                                (s_recipeCursor < g_recipeCount - 1) ? s_recipeCursor + 1 : 0;
                            g_buttons.clearPress(PIN_BTN_F2_DOWN);
                        }
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_menuScreen = MENU_CALIB_SUBMENU;
                            g_buttons.clearPress(PIN_BTN_F3_LEFT);
                        }
                        if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            g_buttons.clearPress(PIN_BTN_S_SELECT);
                            if (g_recipeCount > 0 && s_recipeCursor < g_recipeCount) {
                                if (blockedBy) {
                                    g_message = blockedBy;
                                    break;
                                }
                                s_calibRecipe = g_recipes[s_recipeCursor];
                                g_pid.reset();
                                g_tempReader.resetFilters();
                                g_tempHistory.clear();
                                g_prevStage = STAGE_IDLE;
                                g_prevZone = -1;
                                s_calibTest.start(s_calibRecipe.peakTemp,
                                                  (uint32_t)(esp_timer_get_time() / 1000));
                                g_systemState = STATE_CALIB_TEST;
                            }
                        }
                        g_display.renderRecipeList(g_recipes, g_recipeCount, s_recipeCursor);
                        break;

                    case MENU_CALIB_RESULTS:
                        g_display.renderCalibTestResults(
                            s_calibOldRamp, s_calibNewRamp, s_calibOldReflow, s_calibNewReflow,
                            s_calibTest.data().heatRate, s_calibTest.data().coolRate,
                            s_calibTest.data().heatDeadTimeMs, s_calibTest.data().coolDeadTimeMs,
                            g_recipeCount);
                        if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            g_buttons.clearPress(PIN_BTN_S_SELECT);
                            g_calib = s_calibTest.data();
                            g_calibSeq++;
                            applyCalibToAllRecipes(g_calib.heatRate);
                            saveSettings();
                            saveCalibData(g_calib);
                            g_tuner.setDeadTime(g_calib.heatDeadTimeMs / 1000.0f,
                                                g_calib.coolDeadTimeMs / 1000.0f);
                            ESP_LOGI(TAG, "Calib seq %lu saved and applied to all recipes",
                                     (unsigned long)g_calibSeq);
                            g_menuScreen = MENU_CALIB_SUBMENU;
                        }
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_buttons.clearPress(PIN_BTN_F3_LEFT);
                            g_menuScreen = MENU_CALIB_SUBMENU;
                        }
                        break;

                    case MENU_CALIB_INFO:
                        if (g_buttons.isPressed(PIN_BTN_F1_UP)) {
                            g_buttons.clearPress(PIN_BTN_F1_UP);
                            if (s_calibInfoPage != 1 && g_recipeCount > 0) {
                                s_calibInfoRecipeIdx = (s_calibInfoRecipeIdx > 0)
                                                           ? s_calibInfoRecipeIdx - 1
                                                           : g_recipeCount - 1;
                            }
                        }
                        if (g_buttons.isPressed(PIN_BTN_F2_DOWN)) {
                            g_buttons.clearPress(PIN_BTN_F2_DOWN);
                            if (s_calibInfoPage != 1 && g_recipeCount > 0) {
                                s_calibInfoRecipeIdx = (s_calibInfoRecipeIdx < g_recipeCount - 1)
                                                           ? s_calibInfoRecipeIdx + 1
                                                           : 0;
                            }
                        }
                        if (g_buttons.isPressed(PIN_BTN_F3_LEFT)) {
                            g_buttons.clearPress(PIN_BTN_F3_LEFT);
                            g_menuScreen = MENU_CALIB_SUBMENU;
                        }
                        if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                            g_buttons.clearPress(PIN_BTN_S_SELECT);
                            s_calibInfoPage = (s_calibInfoPage + 1) % 3;
                        }
                        g_display.renderCalibInfo(s_calibInfoRecipeIdx, g_recipeCount, g_recipes,
                                                  g_calib.heatRate, g_calib.coolRate,
                                                  g_calib.heatDeadTimeMs, g_calib.coolDeadTimeMs,
                                                  s_calibInfoPage);
                        break;

                    default:
                        g_display.renderMainMenu(0);
                        break;
                }
                break;

            case STATE_RUNNING:
            case STATE_BAKING:
                if (g_buttons.isPressed(PIN_BTN_F3_LEFT) || g_buttons.isPressed(PIN_BTN_F4_RIGHT)) {
                    s_showPlot = !s_showPlot;
                    g_buttons.clearPress(PIN_BTN_F3_LEFT);
                    g_buttons.clearPress(PIN_BTN_F4_RIGHT);
                }
                // Ending a run needs two presses, so that a single accidental one does no harm
                if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                    g_buttons.clearPress(PIN_BTN_S_SELECT);
                    if (stopConfirmPasses > 0) {
                        g_stopRequested = true;
                        stopConfirmPasses = 0;
                    } else if (!g_stopRequested) {
                        stopConfirmPasses = MESSAGE_PASSES;
                    }
                }
                if (stopConfirmPasses > 0)
                    stopConfirmPasses--;
                {
                    const char* hint = g_stopRequested         ? "Stopped, cooling down"
                                       : stopConfirmPasses > 0 ? "Press S again to stop"
                                                               : "S:Stop";
                    if (s_showPlot) {
                        g_display.renderLivePlot(g_tempHistory.data(), g_tempHistory.count(),
                                                 localTelemetry.setpoint, hint);
                    } else {
                        g_display.renderRunning(localTelemetry, hint);
                    }
                }
                break;

            case STATE_CALIB_TEST:
                if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                    g_buttons.clearPress(PIN_BTN_S_SELECT);
                    g_pid.setRawHeaterPower(0.0f);
                    g_pid.setRawCoolingPower(0.0f);
                    g_pid.reset();
                    g_systemState = STATE_MENU;
                    g_menuScreen = MENU_CALIB_SUBMENU;
                }
                {
                    const bool isCooling = s_calibTest.isCooling();
                    const int band = s_calibTest.band();
                    const CalibData& measured = s_calibTest.data();
                    const float maxRate =
                        isCooling ? -measured.coolRate[band] : measured.heatRate[band];
                    g_display.renderCalibTestRunning(isCooling, band + 1, localTelemetry.actualTemp,
                                                     maxRate, s_calibTest.currentRate(),
                                                     s_calibTest.elapsedSec(), g_tempHistory.data(),
                                                     g_tempHistory.count());
                }
                break;

            case STATE_ESTOP:
                if (g_safety.canAcknowledge()) {
                    g_display.renderEstop(stopReasonText(g_stopReason), "Press SELECT to",
                                          "acknowledge.", g_lastTemps);
                } else if (g_stopReason == STOP_HEATER_STUCK) {
                    g_display.renderEstop(stopReasonText(g_stopReason), "Disconnect mains power!",
                                          "Then let oven cool.", g_lastTemps);
                } else {
                    g_display.renderEstop(stopReasonText(g_stopReason), "Too hot. Wait for",
                                          "oven to cool.", g_lastTemps);
                }
                if (!g_safety.canAcknowledge()) {
                    // Not cooled down yet. Presses made now must not count once it has cooled down.
                    g_buttons.clearPress(PIN_BTN_S_SELECT);
                } else if (g_buttons.isPressed(PIN_BTN_S_SELECT)) {
                    g_pid.reset();
                    g_systemState = STATE_MENU;
                    g_menuScreen = MENU_MAIN;
                    g_stopReason = STOP_NONE;
                    g_pid.clearEmergencyStop();
                    g_buzzer.stop();
                    g_buttons.clearPress(PIN_BTN_S_SELECT);
                }
                break;

            default:
                break;
        }

        waitForPeriod(lastWake, pdMS_TO_TICKS(30));
    }
}

extern "C" void app_main() {
    ESP_LOGI(TAG, "OvenController v%d.%d.%d starting...", FIRMWARE_VERSION_MAJOR,
             FIRMWARE_VERSION_MINOR, FIRMWARE_VERSION_PATCH);

    // First of all, so that both outputs are off during the rest of the startup
    g_pid.init();
    if (restartedAfterFailure()) {
        ESP_LOGE(TAG, "Restarted after a failure, reset reason %d", (int)esp_reset_reason());
        g_pid.emergencyStop();
        g_stopReason = STOP_RESTART;
    }

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    i2c_master_bus_handle_t bus_handle = nullptr;
    i2c_master_bus_config_t i2c_cfg = {};
    i2c_cfg.i2c_port = I2C_NUM_0;
    i2c_cfg.sda_io_num = PIN_I2C_SDA;
    i2c_cfg.scl_io_num = PIN_I2C_SCL;
    i2c_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    i2c_cfg.glitch_ignore_cnt = 7;
    i2c_cfg.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&i2c_cfg, &bus_handle) != ESP_OK) {
        // Every temperature reading then reports a fault, so nothing can run.
        ESP_LOGE(TAG, "I2C bus initialisation failed");
        bus_handle = nullptr;
    }

    g_tempReader.init(bus_handle);

    g_buttons.init();
    g_buzzer.init();

    // Calibration first, because loading the recipes may need it
    loadCalibData(g_calib);
    loadSettings();
    g_tempReader.setCalibrationOffset(0, g_settings.tc1Offset);
    g_tempReader.setCalibrationOffset(1, g_settings.tc2Offset);
    {
        g_tuner.setDeadTime(g_calib.heatDeadTimeMs / 1000.0f, g_calib.coolDeadTimeMs / 1000.0f);
        ESP_LOGI(TAG, "Dead time H:%lums C:%lums, calibSeq=%lu",
                 (unsigned long)g_calib.heatDeadTimeMs, (unsigned long)g_calib.coolDeadTimeMs,
                 (unsigned long)g_calibSeq);
    }

    g_pid.measureLineFrequency();
    {
        nvs_handle_t nvs;
        if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs) == ESP_OK) {
            uint32_t stored = 0;
            esp_err_t err = nvs_get_u32(nvs, "zcHalfCycUs", &stored);
            uint32_t measured = g_pid.getHalfCycleUs();
            int32_t diff = (int32_t)(measured - stored);
            if (err != ESP_OK || diff < -50 || diff > 50) {
                nvs_set_u32(nvs, "zcHalfCycUs", measured);
                nvs_commit(nvs);
                ESP_LOGI(TAG, "Saved ZC half-cycle %" PRIu32 " us to NVS", measured);
            }
            nvs_close(nvs);
        }
    }

    g_telemetryQueue = xQueueCreate(1, sizeof(ThermalTelemetry));

    // Before the tasks start, because the UI task draws at once
    g_display.init();
    {
        char verBuf[24];
        snprintf(verBuf, sizeof(verBuf), "%d.%d.%d", FIRMWARE_VERSION_MAJOR, FIRMWARE_VERSION_MINOR,
                 FIRMWARE_VERSION_PATCH);
        float lf = g_pid.getLineFrequency();
        g_display.splash(verBuf, lf);
        ESP_LOGI(TAG, "Splash: v%s, %.1f Hz", verBuf, lf);
    }
    vTaskDelay(pdMS_TO_TICKS(1000)); // keep the splash screen readable

    initWatchdog();
    if (xTaskCreatePinnedToCore(controlTask, "control", 4096, NULL, 3, NULL, 0) != pdPASS ||
        xTaskCreatePinnedToCore(uiTask, "ui", 8192, NULL, 1, NULL, 1) != pdPASS) {
        ESP_LOGE(TAG, "Cannot create tasks");
        abort();
    }

    ESP_LOGI(TAG, "Startup complete, calibSeq=%lu", (unsigned long)g_calibSeq);

    vTaskDelete(NULL);
}
