#pragma once

#include "SharedData.h"
#include "CalibrationTest.h"
#include <stdint.h>

class AITuner {
public:
    AITuner();
    int selectZone(ReflowStage stage) const;
    PidGains scheduleHeaterGains(const PidGains* zoneGains, int zone) const;
    PidGains scheduleCoolingGains(const PidGains* zoneGains, int zone) const;
    // Gains for a recipe that has not been calibrated
    static void setDefaultGains(ReflowRecipe& recipe);
    // Heater gains from a full-power step: time until the temperature responds, and its rate.
    // Uses the SIMC rules for a slow process, which overshoot less than Ziegler-Nichols.
    static PidGains gainsFromStepResponse(float deadTimeSec, float ratePerSec);
    // Sets all gains from a calibration: each stage uses the rate measured at its temperature
    static void applyCalibration(ReflowRecipe& recipe, const CalibData& calib);
    // Heater power for a ramp, from the heating rate measured at this temperature
    static float feedforward(const CalibData& calib, float rampRate, float temp);
    void setDeadTime(float heatDeadTimeSec, float coolDeadTimeSec);
    float getHeatDeadTime() const;
    float getCoolDeadTime() const;
    void reset();
    void resetMetrics(ZoneMetrics& m) const;
    void updateMetrics(ZoneMetrics& m, float temp, float setpoint) const;
    void fineTuneZone(const ZoneMetrics& m, PidGains& g) const;

private:
    float _heatDeadTimeSec;
    float _coolDeadTimeSec;
};
