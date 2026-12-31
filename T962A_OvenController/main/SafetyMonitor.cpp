#include "SafetyMonitor.h"

bool SafetyMonitor::update(const TemperatureData& t, bool active) {
    if (t.overTemp) {
        _hot = true;
    } else if (!t.fault && t.maxTemp < OVERTEMP_RELEASE_C) {
        // Only a valid reading can show that the oven has cooled down
        _hot = false;
    }
    _sensorsOk = !t.fault;

    return t.overTemp || (active && t.fault);
}
