#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "driver/i2c_master.h"

#include "Config.h"
#include "BresenhamPID.h"
#include "ButtonDebouncer.h"
#include "Buzzer.h"
#include "DisplayRenderer.h"
#include "OvenControl.h"
#include "OvenLink.h"
#include "OvenUi.h"
#include "Storage.h"
#include "TemperatureReader.h"

// Startup and the two tasks. The control task owns s_control, the UI task owns s_ui and s_data.
// They exchange only the messages in OvenLink.h.

static const char* TAG = "OvenCtrl";

// The queues copy each message, so a task never sees one that is half written
class QueueLink : public OvenLink {
public:
    bool init() {
        _commands = xQueueCreate(4, sizeof(OvenCommand));
        _statuses = xQueueCreate(1, sizeof(OvenStatus));
        return _commands && _statuses;
    }
    // UI task
    bool send(const OvenCommand& command) override {
        return xQueueSend(_commands, &command, 0) == pdTRUE;
    }
    OvenStatus status() override {
        OvenStatus status;
        xQueuePeek(_statuses, &status, 0);
        return status;
    }
    void emergencyStop() override {
        BresenhamPID::emergencyStop();
    }
    bool isStopped() override {
        return BresenhamPID::isEstopped();
    }
    uint32_t stopCount() override {
        return BresenhamPID::stopCount();
    }
    // Control task
    bool receive(OvenCommand& command) {
        return xQueueReceive(_commands, &command, 0) == pdTRUE;
    }
    void publish(const OvenStatus& status) {
        xQueueOverwrite(_statuses, &status);
    }

private:
    QueueHandle_t _commands = nullptr;
    QueueHandle_t _statuses = nullptr;
};

static BresenhamPID s_pid;
static TemperatureReader s_sensors;
static OvenControl s_control(s_pid, s_sensors);
static QueueLink s_link;

static OvenData s_data;
static DisplayRenderer s_display;
static ButtonDebouncer s_buttons;
static Buzzer s_buzzer;
static OvenUi s_ui(s_link, s_data, s_display, s_buttons, s_buzzer);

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

// Core 0. Only this task uses I2C.
static void controlTask(void*) {
    TickType_t lastWake = xTaskGetTickCount();
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    static OvenCommand command;
    while (1) {
        esp_task_wdt_reset();
        while (s_link.receive(command))
            s_control.handle(command, esp_timer_get_time());
        s_control.sample(esp_timer_get_time());
        s_link.publish(s_control.status());
        waitForPeriod(lastWake, pdMS_TO_TICKS(s_control.samplePeriodMs()));
    }
}

// Core 1
static void uiTask(void*) {
    TickType_t lastWake = xTaskGetTickCount();
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    while (1) {
        esp_task_wdt_reset();
        s_ui.update();
        waitForPeriod(lastWake, pdMS_TO_TICKS(UI_PERIOD_MS));
    }
}

static void initNvs() {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
}

static i2c_master_bus_handle_t initI2c() {
    i2c_master_bus_handle_t bus = nullptr;
    i2c_master_bus_config_t cfg = {};
    cfg.i2c_port = I2C_NUM_0;
    cfg.sda_io_num = PIN_I2C_SDA;
    cfg.scl_io_num = PIN_I2C_SCL;
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.glitch_ignore_cnt = 7;
    cfg.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&cfg, &bus) != ESP_OK) {
        // Every temperature reading then reports a fault, so nothing can run.
        ESP_LOGE(TAG, "I2C bus initialisation failed");
        return nullptr;
    }
    return bus;
}

extern "C" void app_main() {
    char version[24];
    snprintf(version, sizeof(version), "%d.%d.%d", FIRMWARE_VERSION_MAJOR, FIRMWARE_VERSION_MINOR,
             FIRMWARE_VERSION_PATCH);
    ESP_LOGI(TAG, "OvenController v%s starting...", version);

    // First of all, so that both outputs are off during the rest of the startup
    s_pid.init();
    if (restartedAfterFailure()) {
        ESP_LOGE(TAG, "Restarted after a failure, reset reason %d", (int)esp_reset_reason());
        s_control.beginStopped(STOP_RESTART);
    }

    initNvs();
    s_sensors.init(initI2c());
    s_buttons.init();
    s_buzzer.init();

    s_ui.showMessage(loadData(s_data));
    s_sensors.setCalibrationOffset(0, s_data.settings.tc1Offset);
    s_sensors.setCalibrationOffset(1, s_data.settings.tc2Offset);
    s_pid.measureLineFrequency();

    // Before the tasks start, because the UI task draws at once
    s_display.init();
    s_display.splash(version, s_pid.getLineFrequency());
    vTaskDelay(pdMS_TO_TICKS(1000)); // keep the splash screen readable

    initWatchdog();
    if (!s_link.init()) {
        ESP_LOGE(TAG, "Cannot create queues");
        abort();
    }
    s_link.publish(s_control.status());
    if (xTaskCreatePinnedToCore(controlTask, "control", 4096, NULL, 3, NULL, 0) != pdPASS ||
        xTaskCreatePinnedToCore(uiTask, "ui", 8192, NULL, 1, NULL, 1) != pdPASS) {
        ESP_LOGE(TAG, "Cannot create tasks");
        abort();
    }
    ESP_LOGI(TAG, "Startup complete, %" PRId32 " recipes", s_data.recipeCount);
    vTaskDelete(NULL);
}
