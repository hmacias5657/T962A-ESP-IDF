#pragma once

#include "OvenLink.h"
#include "BresenhamPID.h"
#include "ProfileEngine.h"
#include "SafetyMonitor.h"
#include "AITuner.h"
#include <stdint.h>

// Runs the oven: checks the temperatures, follows profiles and switches the outputs. Used only by
// the control task.
class OvenControl {
public:
    OvenControl(BresenhamPID& pid, TemperatureSource& sensors) : _pid(pid), _sensors(sensors) {}

    // Starts with all outputs blocked, for example after a crash
    void beginStopped(StopReason reason);
    void handle(const OvenCommand& command, int64_t nowUs);
    // Takes and checks one temperature sample. Every SAMPLES_PER_PID_INTERVAL samples it also does
    // one control step, if a run or calibration test is active.
    void sample(int64_t nowUs);
    // Time until the next sample
    uint32_t samplePeriodMs() const;
    const OvenStatus& status() const {
        return _status;
    }

private:
    BresenhamPID& _pid;
    TemperatureSource& _sensors;
    SafetyMonitor _safety;
    ProfileEngine _profile;
    AITuner _tuner;
    CalibrationTest _calibTest;
    OvenStatus _status;
    uint32_t _sample = 0; // position within the PID interval

    ReflowRecipe _recipe = {}; // the running one; its gains are tuned during the run
    int _recipeIndex = -1;
    CalibData _calib = {};
    ZoneMetrics _metrics = {};
    ReflowStage _prevStage = STAGE_IDLE;
    int _prevZone = -1;

    bool isActive() const;
    void start(const OvenCommand& command, OvenState state, int64_t nowUs);
    void stop(StopReason reason);
    void runStep(const TemperatureData& temps, int64_t nowUs);
    void calibStep(const TemperatureData& temps, int64_t nowUs);
    void tuneAfterStage(ReflowStage stage, int zone);
};
