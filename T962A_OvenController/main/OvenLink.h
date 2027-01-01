#pragma once

#include "SharedData.h"
#include "CalibrationTest.h"
#include "SafetyMonitor.h"
#include <stdint.h>

// Messages between the control task, which owns the oven, and the UI task, which owns the recipes
// and settings. The tasks share no other data.

enum OvenState : uint8_t {
    OVEN_IDLE = 0,
    OVEN_REFLOW,
    OVEN_BAKE,
    OVEN_CALIBRATION,
    OVEN_STOPPED // everything is off until the user acknowledges it
};

enum OvenCommandType : uint8_t {
    CMD_START_REFLOW,
    CMD_START_BAKE,
    CMD_START_CALIBRATION,
    CMD_FINISH, // end the run normally, with a cooldown
    CMD_CANCEL_CALIBRATION,
    CMD_ACKNOWLEDGE,
    CMD_SET_OFFSETS
};

struct OvenCommand {
    OvenCommandType type;
    ReflowRecipe recipe; // for the start commands
    int recipeIndex;     // returned with the result; -1 for a bake
    CalibData calib;     // for the feedforward of a run
    uint32_t stopCount;  // CMD_ACKNOWLEDGE: the stop that the user saw
    float offsets[2];    // CMD_SET_OFFSETS
};

// What a completed run or calibration test produced
struct OvenResult {
    uint32_t count; // increases with each result
    bool calibration;
    int recipeIndex;
    bool tuned; // heaterGains are better than those of the recipe
    PidGains heaterGains[PID_ZONES];
    CalibData calib;
};

struct OvenStatus {
    OvenState state = OVEN_IDLE;
    StopReason stopReason = STOP_NONE;
    bool canAcknowledge = false; // the oven is safe again; the E-STOP must be released as well
    bool stopButtonOpen = false; // E-STOP pressed, or its wire broken
    // Why no run can start, or nullptr. Not before the first temperature reading.
    const char* startBlockedBy = "Cannot start: sensors";
    TemperatureData temps = {};
    ThermalTelemetry telemetry = {};
    uint32_t controlSteps = 0; // increases with each new telemetry value
    bool finishing = false;    // the user ended the run
    bool calibCooling = false;
    int calibBand = 0;
    float calibRate = 0.0f;
    CalibData calibData = {};
    OvenResult result = {};
    uint32_t commandsHandled = 0;
};

// The UI task's connection to the oven
class OvenLink {
public:
    virtual ~OvenLink() = default;
    virtual bool send(const OvenCommand& command) = 0; // false if it could not be delivered
    virtual OvenStatus status() = 0;
    // The stop latch itself, which the E-STOP button sets without the control task
    virtual bool isStopped() = 0;
    virtual uint32_t stopCount() = 0;
};

// Where the control task gets its temperatures from
class TemperatureSource {
public:
    virtual ~TemperatureSource() = default;
    virtual TemperatureData readSensors() = 0;
    virtual void setCalibrationOffset(int sensor, float offset) = 0;
    virtual void resetFilters() = 0;
};
