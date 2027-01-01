#include "unity.h"
#include <cmath>
#include "driver/gpio.h"
#include "TemperatureReader.h"
#include "SafetyMonitor.h"

// Simulated ADS1015. As on the real chip, the conversion register keeps the previous result
// until the new conversion finishes.
struct FakeAds {
    int16_t input[4];
    uint16_t config;
    int16_t conversion;
    int busyPolls;   // status reads needed before a conversion finishes; -1 = never
    int pollsLeft;
    int failNext;    // number of upcoming transfers that fail; -1 = all
    bool failConversionRead;
    int spikeCounts;  // returned once, instead of the next conversion; 0 = none
    bool addFails;
    i2c_device_config_t device;
};
static FakeAds g_ads;

static bool transferFails() {
    if (g_ads.failNext == 0)
        return false;
    if (g_ads.failNext > 0)
        g_ads.failNext--;
    return true;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t, const i2c_device_config_t* cfg,
                                    i2c_master_dev_handle_t* dev) {
    if (g_ads.addFails)
        return ESP_FAIL;
    g_ads.device = *cfg;
    *dev = &g_ads;
    return ESP_OK;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t, const uint8_t* data, size_t len, int) {
    if (transferFails())
        return ESP_FAIL;
    TEST_ASSERT_EQUAL_INT(3, len);
    TEST_ASSERT_EQUAL_INT(1, data[0]);
    g_ads.config = (uint16_t)((data[1] << 8) | data[2]);
    g_ads.pollsLeft = g_ads.busyPolls;
    return ESP_OK;
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t, const uint8_t* tx, size_t,
                                      uint8_t* rx, size_t, int) {
    if (transferFails())
        return ESP_FAIL;
    uint16_t value;
    if (tx[0] == 1) {
        bool ready = g_ads.pollsLeft == 0;
        if (g_ads.pollsLeft > 0)
            g_ads.pollsLeft--;
        if (ready) {
            int mux = (g_ads.config >> 12) & 7;
            TEST_ASSERT_TRUE(mux >= 4);  // single-ended input
            g_ads.conversion = g_ads.input[mux - 4];
            if (g_ads.spikeCounts != 0) {
                g_ads.conversion = (int16_t)g_ads.spikeCounts;
                g_ads.spikeCounts = 0;
            }
        }
        value = (uint16_t)((g_ads.config & 0x7FFF) | (ready ? 0x8000 : 0));
    } else {
        if (g_ads.failConversionRead)
            return ESP_FAIL;
        value = (uint16_t)(g_ads.conversion * 16);
    }
    rx[0] = (uint8_t)(value >> 8);
    rx[1] = (uint8_t)(value & 0xFF);
    return ESP_OK;
}

static int g_bus;

// Converts with the firmware's own scaling; test_ad8495_scaling checks that scaling
static int16_t countsFor(float celsius) {
    float volts = TC_AMP_OFFSET_V + celsius * TC_AMP_SENSITIVITY;
    return (int16_t)(volts * 2048.0f / ADS1015_FSR_VOLTS + 0.5f);
}

static void setTemperatures(float tc1, float tc2) {
    g_ads.input[0] = countsFor(tc1);
    g_ads.input[1] = countsFor(tc2);
}

void setUp(void) {
    g_ads = {};
    g_ads.busyPolls = 1;
    g_ads.conversion = countsFor(222.0f);  // stale value from an earlier conversion
}
void tearDown(void) {}

void test_each_channel_reads_its_own_input(void) {
    ADS1015_Driver ads;
    TEST_ASSERT_TRUE(ads.init(&g_bus));
    TEST_ASSERT_EQUAL_HEX(0x48, g_ads.device.device_address);  // ADDR pin to GND
    TEST_ASSERT_TRUE(g_ads.device.scl_speed_hz > 0 && g_ads.device.scl_speed_hz <= 400000);
    for (int ch = 0; ch < 4; ch++)
        g_ads.input[ch] = (int16_t)(100 * (ch + 1));
    for (int ch = 0; ch < 4; ch++) {
        int16_t raw = 0;
        TEST_ASSERT_TRUE(ads.readChannel(ch, raw));
        TEST_ASSERT_EQUAL_INT(100 * (ch + 1), raw);
    }
    int16_t raw = 0;
    TEST_ASSERT_FALSE(ads.readChannel(4, raw));
}

void test_negative_input_keeps_sign(void) {
    ADS1015_Driver ads;
    ads.init(&g_bus);
    g_ads.input[0] = -5;
    int16_t raw = 0;
    TEST_ASSERT_TRUE(ads.readChannel(0, raw));
    TEST_ASSERT_EQUAL_INT(-5, raw);
}

void test_waits_for_slow_conversion(void) {
    ADS1015_Driver ads;
    ads.init(&g_bus);
    g_ads.busyPolls = 4;
    g_ads.input[1] = 321;
    int16_t raw = 0;
    TEST_ASSERT_TRUE(ads.readChannel(1, raw));
    TEST_ASSERT_EQUAL_INT(321, raw);
}

void test_failures_are_reported_and_leave_value_unchanged(void) {
    ADS1015_Driver ads;
    ads.init(&g_bus);
    int16_t raw = 77;
    g_ads.busyPolls = -1;
    TEST_ASSERT_FALSE(ads.readChannel(0, raw));
    g_ads.busyPolls = 1;
    g_ads.failNext = -1;
    TEST_ASSERT_FALSE(ads.readChannel(0, raw));
    TEST_ASSERT_EQUAL_INT(77, raw);
}

void test_failed_result_read_is_reported(void) {
    ADS1015_Driver ads;
    ads.init(&g_bus);
    g_ads.input[0] = 321;
    g_ads.failConversionRead = true;
    int16_t raw = 77;
    TEST_ASSERT_FALSE(ads.readChannel(0, raw));
    TEST_ASSERT_EQUAL_INT(77, raw);
}

void test_both_thermocouples_are_read(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    setTemperatures(100.0f, 120.0f);
    TemperatureData d = reader.readSensors();
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, d.tc1);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 120.0f, d.tc2);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 110.0f, d.avg);
    TEST_ASSERT_FALSE(d.fault);
}

void test_large_difference_is_a_fault(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    setTemperatures(100.0f, 100.0f + SPATIAL_DELTA_C + 5.0f);
    TEST_ASSERT_TRUE(reader.readSensors().fault);
}

void test_disconnected_tc2_is_a_fault(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    setTemperatures(30.0f, 0.0f);
    TEST_ASSERT_TRUE(reader.readSensors().fault);
}

void test_single_transfer_error_is_retried(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    setTemperatures(100.0f, 100.0f);
    g_ads.failNext = 1;
    TemperatureData d = reader.readSensors();
    TEST_ASSERT_FALSE(d.fault);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, d.avg);
}

void test_three_attempts_are_made(void) {
    for (int failures = 2; failures <= 3; failures++) {
        TemperatureReader reader;
        reader.init(&g_bus);
        setTemperatures(100.0f, 100.0f);
        g_ads.failNext = failures;
        TEST_ASSERT_EQUAL(failures == 3, reader.readSensors().fault);
    }
}

void test_noise_is_filtered_but_the_limit_is_not(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    setTemperatures(100.0f, 100.0f);
    reader.readSensors();
    setTemperatures(120.0f, 130.0f);
    TemperatureData d = reader.readSensors();
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 103.0f, d.tc1);  // 15% of the step
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 104.5f, d.tc2);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 130.0f, d.maxTemp);
    for (int i = 0; i < 40; i++)
        d = reader.readSensors();
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 120.0f, d.tc1);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 130.0f, d.tc2);
    setTemperatures(60.0f, 60.0f);
    reader.resetFilters();
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 60.0f, reader.readSensors().avg);
}

void test_offsets_apply_to_every_value(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    reader.setCalibrationOffset(0, 3.0f);
    reader.setCalibrationOffset(1, -4.0f);
    setTemperatures(100.0f, 100.0f);
    // The second reading fails and repeats the first one
    for (int failing = 0; failing < 2; failing++) {
        g_ads.failNext = failing ? -1 : 0;
        TemperatureData d = reader.readSensors();
        TEST_ASSERT_EQUAL(failing == 1, d.fault);
        TEST_ASSERT_FLOAT_WITHIN(0.5f, 103.0f, d.tc1);
        TEST_ASSERT_FLOAT_WITHIN(0.5f, 96.0f, d.tc2);
        TEST_ASSERT_FLOAT_WITHIN(0.5f, 99.5f, d.avg);
        TEST_ASSERT_FLOAT_WITHIN(0.1f, 7.0f, d.delta);
        TEST_ASSERT_FLOAT_WITHIN(0.5f, 103.0f, d.maxTemp);
    }
}

void test_lost_converter_is_a_fault_and_keeps_last_reading(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    setTemperatures(100.0f, 100.0f);
    reader.readSensors();
    g_ads.failNext = -1;
    TemperatureData d = reader.readSensors();
    TEST_ASSERT_TRUE(d.fault);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, d.avg);
    // Recovers once the converter responds again
    g_ads.failNext = 0;
    TEST_ASSERT_FALSE(reader.readSensors().fault);
}

void test_failed_init_is_a_fault(void) {
    g_ads.addFails = true;
    TEST_ASSERT_FALSE(ADS1015_Driver().init(&g_bus));
    TemperatureReader reader;
    reader.init(&g_bus);
    setTemperatures(100.0f, 100.0f);
    TEST_ASSERT_TRUE(reader.readSensors().fault);
    TemperatureReader noBus;
    g_ads.addFails = false;
    noBus.init(nullptr);
    TEST_ASSERT_TRUE(noBus.readSensors().fault);
}

// --- Amplifier scaling ---
// Fixed values from the AD8495 datasheet (5 mV/°C) and the ADS1015 (2 mV per count)
void test_ad8495_scaling(void) {
    const int offsetCounts = (int)(TC_AMP_OFFSET_V * 500.0f + 0.5f);
    TemperatureReader reader;
    reader.init(&g_bus);
    g_ads.input[0] = (int16_t)(offsetCounts + 250);  // +0.5 V
    g_ads.input[1] = (int16_t)(offsetCounts + 325);  // +0.65 V
    TemperatureData d = reader.readSensors();
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, d.tc1);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 130.0f, d.tc2);
}

void test_amplifier_without_power_is_a_fault(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    g_ads.input[0] = 0;
    g_ads.input[1] = 0;
    TEST_ASSERT_TRUE(reader.readSensors().fault);
}

void test_amplifier_at_full_output_stops(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    setTemperatures(100.0f, 100.0f);
    g_ads.input[1] = 1600;  // 3.2 V
    TEST_ASSERT_TRUE(reader.readSensors().overTemp);
}

// --- Over-temperature ---
void test_one_hot_sensor_trips_at_once(void) {
    // Each sensor in turn. The average and the filtered value are both still below the limit.
    for (int hot = 0; hot < 2; hot++) {
        TemperatureReader reader;
        reader.init(&g_bus);
        setTemperatures(OVERTEMP_C - 25.0f, OVERTEMP_C - 25.0f);
        TEST_ASSERT_FALSE(reader.readSensors().overTemp);
        g_ads.input[hot] = countsFor(OVERTEMP_C + 5.0f);
        TemperatureData d = reader.readSensors();
        TEST_ASSERT_TRUE(d.avg < OVERTEMP_C);
        TEST_ASSERT_TRUE(d.overTemp);
        TEST_ASSERT_FLOAT_WITHIN(0.5f, OVERTEMP_C + 5.0f, d.maxTemp);
    }
}

void test_overtemp_uses_calibration_offset(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    reader.setCalibrationOffset(1, 10.0f);
    setTemperatures(OVERTEMP_C - 5.0f, OVERTEMP_C - 5.0f);
    TEST_ASSERT_TRUE(reader.readSensors().overTemp);
}

void test_single_spike_does_not_trip(void) {
    TemperatureReader reader;
    reader.init(&g_bus);
    setTemperatures(100.0f, 100.0f);
    g_ads.spikeCounts = countsFor(350.0f);
    TemperatureData d = reader.readSensors();
    TEST_ASSERT_FALSE(d.overTemp);
    TEST_ASSERT_FALSE(d.fault);
    g_ads.spikeCounts = -20;
    TEST_ASSERT_FALSE(reader.readSensors().fault);
}

// --- SafetyMonitor ---
static TemperatureData sampleAt(float maxTemp, bool fault = false) {
    TemperatureData t = {};
    t.tc1 = maxTemp;
    t.tc2 = maxTemp;
    t.maxTemp = maxTemp;
    t.overTemp = maxTemp > OVERTEMP_C;
    t.fault = fault;
    return t;
}

// One sample 0.2 s after the previous one, with a normal mains signal
static uint32_t s_nowMs = 0;
static uint32_t s_pulses = 0;
static StopReason check(SafetyMonitor& m, const TemperatureData& t, bool active,
                        float duty = 0.0f, bool mains = true) {
    s_nowMs += 200;
    if (mains)
        s_pulses += 20;
    return m.update(t, {active, s_nowMs, duty, s_pulses});
}

// Changes both temperatures at the given rates until something stops or the time is over.
// Returns the reason, and the time until then in elapsed.
static StopReason simulate(SafetyMonitor& m, float& t1, float& t2, float rate1, float rate2,
                           float duty, bool active, float seconds, float* elapsed = nullptr) {
    for (int i = 1; i <= (int)(seconds * 5.0f); i++) {
        t1 += rate1 * 0.2f;
        t2 += rate2 * 0.2f;
        TemperatureData t = sampleAt(fmaxf(t1, t2));
        t.tc1 = t1;
        t.tc2 = t2;
        StopReason r = check(m, t, active, duty);
        if (elapsed)
            *elapsed = i * 0.2f;
        if (r != STOP_NONE)
            return r;
    }
    return STOP_NONE;
}

void test_overtemp_stops_in_every_state(void) {
    SafetyMonitor running, idle;
    TEST_ASSERT_TRUE(check(running, sampleAt(OVERTEMP_C + 1.0f), true));
    TEST_ASSERT_TRUE(check(idle, sampleAt(OVERTEMP_C + 1.0f), false));
    TEST_ASSERT_FALSE(idle.canStart());
    TEST_ASSERT_FALSE(idle.canAcknowledge());
}

void test_sensor_fault_stops_run_but_only_blocks_start_when_idle(void) {
    SafetyMonitor m;
    TEST_ASSERT_TRUE(check(m, sampleAt(100.0f, true), true));
    TEST_ASSERT_FALSE(check(m, sampleAt(100.0f, true), false));
    TEST_ASSERT_FALSE(m.canStart());
    TEST_ASSERT_TRUE(m.canAcknowledge());
    check(m, sampleAt(100.0f), false);
    TEST_ASSERT_TRUE(m.canStart());
}

void test_no_start_before_first_sample(void) {
    SafetyMonitor m;
    TEST_ASSERT_FALSE(m.canStart());
    TEST_ASSERT_FALSE(check(m, sampleAt(25.0f), false));
    TEST_ASSERT_TRUE(m.canStart());
}

void test_overtemp_stop_holds_until_cooled_with_valid_reading(void) {
    SafetyMonitor m;
    check(m, sampleAt(OVERTEMP_C + 5.0f), true);
    TEST_ASSERT_FALSE(check(m, sampleAt(OVERTEMP_RELEASE_C + 5.0f), false));
    TEST_ASSERT_FALSE(m.canAcknowledge());
    check(m, sampleAt(0.0f, true), false);  // a lost sensor does not prove it is cool
    TEST_ASSERT_FALSE(m.canAcknowledge());
    check(m, sampleAt(OVERTEMP_RELEASE_C - 1.0f), false);
    TEST_ASSERT_TRUE(m.canAcknowledge());
    TEST_ASSERT_TRUE(m.canStart());
}

// --- Mains signal ---
void test_lost_mains_signal_stops_run_within_a_second(void) {
    SafetyMonitor m;
    TEST_ASSERT_EQUAL_INT(STOP_NONE, check(m, sampleAt(100.0f), true));
    int samples = 1;
    while (check(m, sampleAt(100.0f), true, 0.5f, false) == STOP_NONE && samples < 50)
        samples++;
    TEST_ASSERT_TRUE(samples > 1);  // one short gap is tolerated
    TEST_ASSERT_TRUE(samples <= 5);
    TEST_ASSERT_EQUAL_INT(STOP_MAINS_SIGNAL, check(m, sampleAt(100.0f), true, 0.5f, false));
}

void test_no_start_without_mains_signal(void) {
    s_pulses = 0;
    SafetyMonitor m;
    TEST_ASSERT_EQUAL_INT(STOP_NONE, check(m, sampleAt(25.0f), false, 0.0f, false));
    TEST_ASSERT_FALSE(m.canStart());
    check(m, sampleAt(25.0f), false);
    TEST_ASSERT_TRUE(m.canStart());
    for (int i = 0; i < 5; i++)
        TEST_ASSERT_EQUAL_INT(STOP_NONE, check(m, sampleAt(25.0f), false, 0.0f, false));
    TEST_ASSERT_FALSE(m.canStart());
}

// --- Stuck heater ---
void test_stuck_heater_is_detected_when_idle_and_held_until_cooling(void) {
    SafetyMonitor m;
    float t1 = 25.0f, t2 = 25.0f, elapsed = 0.0f;
    TEST_ASSERT_EQUAL_INT(STOP_HEATER_STUCK,
                          simulate(m, t1, t2, 1.0f, 1.0f, 0.0f, false, 200.0f, &elapsed));
    TEST_ASSERT_TRUE(elapsed < 85.0f);
    TEST_ASSERT_FALSE(m.canStart());
    TEST_ASSERT_FALSE(m.canAcknowledge());
    // A steady temperature or a lost sensor does not prove that the heater is off
    TEST_ASSERT_EQUAL_INT(STOP_HEATER_STUCK, check(m, sampleAt(t1), false));
    TEST_ASSERT_EQUAL_INT(STOP_HEATER_STUCK, check(m, sampleAt(0.0f, true), false));
    TEST_ASSERT_EQUAL_INT(STOP_NONE, check(m, sampleAt(t1 - 6.0f), false));
    TEST_ASSERT_TRUE(m.canAcknowledge());
}

void test_stuck_heater_is_seen_by_either_sensor(void) {
    SafetyMonitor first, second;
    float a = 25.0f, b = 25.0f;
    TEST_ASSERT_EQUAL_INT(STOP_HEATER_STUCK, simulate(first, a, b, 1.0f, 0.0f, 0.0f, false, 200.0f));
    a = b = 25.0f;
    TEST_ASSERT_EQUAL_INT(STOP_HEATER_STUCK,
                          simulate(second, a, b, 0.0f, 1.0f, 0.0f, false, 200.0f));
}

void test_stuck_heater_release_counts_from_the_highest_temperature(void) {
    SafetyMonitor m;
    float t1 = 25.0f, t2 = 25.0f;
    simulate(m, t1, t2, 1.0f, 1.0f, 0.0f, false, 200.0f);
    TEST_ASSERT_EQUAL_INT(STOP_HEATER_STUCK, check(m, sampleAt(t1 + 20.0f), false));
    TEST_ASSERT_EQUAL_INT(STOP_HEATER_STUCK, check(m, sampleAt(t1 + 16.0f), false));
    TEST_ASSERT_EQUAL_INT(STOP_NONE, check(m, sampleAt(t1 + 14.0f), false));
}

void test_low_heater_power_is_not_a_stuck_heater(void) {
    SafetyMonitor m;
    float t1 = 25.0f, t2 = 25.0f;
    TEST_ASSERT_EQUAL_INT(STOP_NONE, simulate(m, t1, t2, 0.5f, 0.5f, 0.05f, true, 200.0f));
}

void test_stored_heat_after_switching_off_is_not_a_stuck_heater(void) {
    SafetyMonitor m;
    float t1 = 150.0f, t2 = 150.0f;
    TEST_ASSERT_EQUAL_INT(STOP_NONE, simulate(m, t1, t2, 1.0f, 1.0f, 1.0f, true, 60.0f));
    TEST_ASSERT_EQUAL_INT(STOP_NONE, simulate(m, t1, t2, 0.8f, 0.8f, 0.0f, true, 50.0f));
    TEST_ASSERT_EQUAL_INT(STOP_NONE, simulate(m, t1, t2, -0.5f, -0.5f, 0.0f, true, 120.0f));
}

void test_slow_warming_when_idle_is_not_a_stuck_heater(void) {
    SafetyMonitor m;
    float t1 = 15.0f, t2 = 15.0f;
    TEST_ASSERT_EQUAL_INT(STOP_NONE, simulate(m, t1, t2, 0.02f, 0.02f, 0.0f, false, 1800.0f));
}

void test_commanded_heating_is_not_a_stuck_heater(void) {
    SafetyMonitor m;
    float t1 = 25.0f, t2 = 25.0f;
    TEST_ASSERT_EQUAL_INT(STOP_NONE, simulate(m, t1, t2, 1.0f, 1.0f, 0.3f, true, 200.0f));
}

// --- No heating ---
void test_full_power_without_rise_stops(void) {
    SafetyMonitor m;
    float t1 = 25.0f, t2 = 25.0f, elapsed = 0.0f;
    TEST_ASSERT_EQUAL_INT(STOP_NO_HEATING,
                          simulate(m, t1, t2, 0.0f, 0.0f, 1.0f, true, 200.0f, &elapsed));
    TEST_ASSERT_TRUE(elapsed > 55.0f && elapsed < 65.0f);
}

void test_one_detached_sensor_stops(void) {
    SafetyMonitor first, second;
    float a = 25.0f, b = 25.0f;
    TEST_ASSERT_EQUAL_INT(STOP_NO_HEATING, simulate(first, a, b, 0.0f, 0.5f, 1.0f, true, 70.0f));
    a = b = 25.0f;
    TEST_ASSERT_EQUAL_INT(STOP_NO_HEATING, simulate(second, a, b, 0.5f, 0.0f, 1.0f, true, 70.0f));
    // The sensors also differ from each other
    for (int i = 0; i < 2; i++) {
        SafetyMonitor m;
        a = i ? 80.0f : 30.0f;
        b = i ? 30.0f : 80.0f;
        TEST_ASSERT_EQUAL_INT(STOP_NO_HEATING,
                              simulate(m, a, b, i ? 0.0f : 0.5f, i ? 0.5f : 0.0f, 1.0f, true, 70.0f));
    }
}

void test_sensor_that_falls_off_a_hot_oven_stops(void) {
    SafetyMonitor m;
    float t1 = 240.0f, t2 = 240.0f;
    TEST_ASSERT_EQUAL_INT(STOP_NO_HEATING, simulate(m, t1, t2, 0.0f, -0.3f, 1.0f, true, 70.0f));
}

void test_oven_at_its_power_limit_keeps_running(void) {
    SafetyMonitor m;
    float t1 = 240.0f, t2 = 235.0f;
    TEST_ASSERT_EQUAL_INT(STOP_NONE, simulate(m, t1, t2, 0.02f, 0.0f, 1.0f, true, 300.0f));
}

void test_holding_temperature_keeps_running(void) {
    SafetyMonitor m;
    float t1 = 150.0f, t2 = 150.0f;
    for (int i = 0; i < 60; i++) {
        // Power switches between full and zero around the setpoint
        TEST_ASSERT_EQUAL_INT(STOP_NONE, simulate(m, t1, t2, 0.0f, 0.0f, 1.0f, true, 6.0f));
        TEST_ASSERT_EQUAL_INT(STOP_NONE, simulate(m, t1, t2, 0.0f, 0.0f, 0.0f, true, 2.0f));
    }
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_each_channel_reads_its_own_input);
    RUN_TEST(test_negative_input_keeps_sign);
    RUN_TEST(test_waits_for_slow_conversion);
    RUN_TEST(test_failures_are_reported_and_leave_value_unchanged);
    RUN_TEST(test_failed_result_read_is_reported);
    RUN_TEST(test_both_thermocouples_are_read);
    RUN_TEST(test_large_difference_is_a_fault);
    RUN_TEST(test_disconnected_tc2_is_a_fault);
    RUN_TEST(test_single_transfer_error_is_retried);
    RUN_TEST(test_lost_converter_is_a_fault_and_keeps_last_reading);
    RUN_TEST(test_failed_init_is_a_fault);
    RUN_TEST(test_ad8495_scaling);
    RUN_TEST(test_amplifier_without_power_is_a_fault);
    RUN_TEST(test_amplifier_at_full_output_stops);
    RUN_TEST(test_one_hot_sensor_trips_at_once);
    RUN_TEST(test_overtemp_uses_calibration_offset);
    RUN_TEST(test_single_spike_does_not_trip);
    RUN_TEST(test_overtemp_stops_in_every_state);
    RUN_TEST(test_sensor_fault_stops_run_but_only_blocks_start_when_idle);
    RUN_TEST(test_no_start_before_first_sample);
    RUN_TEST(test_overtemp_stop_holds_until_cooled_with_valid_reading);
    RUN_TEST(test_lost_mains_signal_stops_run_within_a_second);
    RUN_TEST(test_no_start_without_mains_signal);
    RUN_TEST(test_stuck_heater_is_detected_when_idle_and_held_until_cooling);
    RUN_TEST(test_three_attempts_are_made);
    RUN_TEST(test_noise_is_filtered_but_the_limit_is_not);
    RUN_TEST(test_offsets_apply_to_every_value);
    RUN_TEST(test_stuck_heater_is_seen_by_either_sensor);
    RUN_TEST(test_stuck_heater_release_counts_from_the_highest_temperature);
    RUN_TEST(test_low_heater_power_is_not_a_stuck_heater);
    RUN_TEST(test_stored_heat_after_switching_off_is_not_a_stuck_heater);
    RUN_TEST(test_slow_warming_when_idle_is_not_a_stuck_heater);
    RUN_TEST(test_commanded_heating_is_not_a_stuck_heater);
    RUN_TEST(test_full_power_without_rise_stops);
    RUN_TEST(test_one_detached_sensor_stops);
    RUN_TEST(test_sensor_that_falls_off_a_hot_oven_stops);
    RUN_TEST(test_oven_at_its_power_limit_keeps_running);
    RUN_TEST(test_holding_temperature_keeps_running);
    return UNITY_END();
}
