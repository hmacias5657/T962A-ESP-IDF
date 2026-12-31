#include "unity.h"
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
};
static FakeAds g_ads;

static bool transferFails() {
    if (g_ads.failNext == 0)
        return false;
    if (g_ads.failNext > 0)
        g_ads.failNext--;
    return true;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t, const i2c_device_config_t*,
                                    i2c_master_dev_handle_t* dev) {
    if (g_ads.addFails)
        return ESP_FAIL;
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
    t.maxTemp = maxTemp;
    t.overTemp = maxTemp > OVERTEMP_C;
    t.fault = fault;
    return t;
}

void test_overtemp_stops_in_every_state(void) {
    SafetyMonitor running, idle;
    TEST_ASSERT_TRUE(running.update(sampleAt(OVERTEMP_C + 1.0f), true));
    TEST_ASSERT_TRUE(idle.update(sampleAt(OVERTEMP_C + 1.0f), false));
    TEST_ASSERT_FALSE(idle.canStart());
    TEST_ASSERT_FALSE(idle.canAcknowledge());
}

void test_sensor_fault_stops_run_but_only_blocks_start_when_idle(void) {
    SafetyMonitor m;
    TEST_ASSERT_TRUE(m.update(sampleAt(100.0f, true), true));
    TEST_ASSERT_FALSE(m.update(sampleAt(100.0f, true), false));
    TEST_ASSERT_FALSE(m.canStart());
    TEST_ASSERT_TRUE(m.canAcknowledge());
    m.update(sampleAt(100.0f), false);
    TEST_ASSERT_TRUE(m.canStart());
}

void test_no_start_before_first_sample(void) {
    SafetyMonitor m;
    TEST_ASSERT_FALSE(m.canStart());
    TEST_ASSERT_FALSE(m.update(sampleAt(25.0f), false));
    TEST_ASSERT_TRUE(m.canStart());
}

void test_overtemp_stop_holds_until_cooled_with_valid_reading(void) {
    SafetyMonitor m;
    m.update(sampleAt(OVERTEMP_C + 5.0f), true);
    TEST_ASSERT_FALSE(m.update(sampleAt(OVERTEMP_RELEASE_C + 5.0f), false));
    TEST_ASSERT_FALSE(m.canAcknowledge());
    m.update(sampleAt(0.0f, true), false);  // a lost sensor does not prove it is cool
    TEST_ASSERT_FALSE(m.canAcknowledge());
    m.update(sampleAt(OVERTEMP_RELEASE_C - 1.0f), false);
    TEST_ASSERT_TRUE(m.canAcknowledge());
    TEST_ASSERT_TRUE(m.canStart());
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
    return UNITY_END();
}
