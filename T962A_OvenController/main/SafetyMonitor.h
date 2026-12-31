#pragma once

#include "SharedData.h"

// Why the outputs were stopped, in increasing order of priority for the display
enum StopReason : uint8_t {
    STOP_NONE = 0,
    STOP_RESTART, // the controller restarted after a software failure
    STOP_BUTTON,
    STOP_SENSOR,
    STOP_MAINS_SIGNAL, // no zero-crossing pulses, so an output could stay on
    STOP_NO_HEATING,   // full power without a temperature rise: detached sensor or dead heater
    STOP_TOO_SLOW,     // the oven did not reach the profile temperature in time
    STOP_OVERTEMP,
    STOP_HEATER_STUCK // temperature rises although the heater is off
};
const char* stopReasonText(StopReason reason); // for the stop screen

struct SafetyInputs {
    bool active; // a run or calibration test is in progress
    uint32_t nowMs;
    float heaterDuty;     // 0..1, as commanded
    uint32_t mainsPulses; // running count of zero crossings
};

// Decides from each temperature sample when the outputs must stop, and when the user may start a
// run or acknowledge a stop. The control task calls update(); the UI task only reads the result.
class SafetyMonitor {
public:
    // Returns why everything must stop now, or STOP_NONE. Over-temperature and a stuck heater
    // always stop. The other problems stop only an active run; when idle they just prevent
    // starting one, so the menus stay usable.
    StopReason update(const TemperatureData& t, const SafetyInputs& in);

    // Message to show if a run cannot start now, or nullptr if it can.
    const char* startBlockedBy() const;
    bool canStart() const {
        return startBlockedBy() == nullptr;
    }

    // After an over-temperature or stuck-heater stop, true only once the oven has cooled down.
    bool canAcknowledge() const {
        return !_hot && !_stuck;
    }

private:
    volatile bool _sensorsOk = false;
    volatile bool _hot = false;
    volatile bool _stuck = false;
    volatile bool _mainsOk = false;

    uint32_t _lastPulses = 0;
    uint32_t _lastPulseMs = 0;

    // Heater off: lowest temperature in the current window
    bool _heaterOff = false;
    uint32_t _offSinceMs = 0;
    uint32_t _offRefMs = 0;
    float _offRefTemp = 0.0f;
    float _stuckPeak = 0.0f;

    // Heater at full power: temperatures at the start of the current window
    bool _fullPower = false;
    uint32_t _fullRefMs = 0;
    float _fullRefTemp[2] = {};

    void checkMains(const SafetyInputs& in);
    void checkHeaterOff(const TemperatureData& t, const SafetyInputs& in);
    bool checkNoHeating(const TemperatureData& t, const SafetyInputs& in);
};
