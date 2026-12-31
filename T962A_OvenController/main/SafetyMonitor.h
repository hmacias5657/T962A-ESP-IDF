#pragma once

#include "SharedData.h"

// Decides from each temperature sample when the outputs must stop, and when the user may start a
// run or acknowledge a stop. The control task calls update(); the UI task only reads the result.
class SafetyMonitor {
public:
    // active: a run or calibration test is in progress. Returns true if everything must stop now.
    // Over-temperature always stops. A sensor fault stops only an active run; otherwise it just
    // prevents starting one, so the menus stay usable.
    bool update(const TemperatureData& t, bool active);

    // False until the first valid sample.
    bool canStart() const {
        return _sensorsOk && !_hot;
    }

    // After an over-temperature stop, true only once both sensors read below OVERTEMP_RELEASE_C.
    bool canAcknowledge() const {
        return !_hot;
    }

private:
    volatile bool _sensorsOk = false;
    volatile bool _hot = false;
};
