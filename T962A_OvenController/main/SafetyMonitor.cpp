#include "SafetyMonitor.h"
#include <cmath>

StopReason SafetyMonitor::update(const TemperatureData& t, const SafetyInputs& in) {
    if (t.overTemp) {
        _hot = true;
    } else if (!t.fault && t.maxTemp < OVERTEMP_RELEASE_C) {
        // Only a valid reading can show that the oven has cooled down
        _hot = false;
    }
    _sensorsOk = !t.fault;

    checkMains(in);
    checkHeaterOff(t, in);
    const bool noHeating = checkNoHeating(t, in);

    if (_stuck)
        return STOP_HEATER_STUCK;
    if (t.overTemp)
        return STOP_OVERTEMP;
    if (!in.active)
        return STOP_NONE;
    if (t.fault)
        return STOP_SENSOR;
    if (!_mainsOk)
        return STOP_MAINS_SIGNAL;
    if (noHeating)
        return STOP_NO_HEATING;
    return STOP_NONE;
}

const char* SafetyMonitor::startBlockedBy() const {
    if (_stuck)
        return "Heater stuck on!";
    if (_hot)
        return "Cannot start: too hot";
    if (!_sensorsOk)
        return "Cannot start: sensors";
    if (!_mainsOk)
        return "Cannot start: no mains";
    return nullptr;
}

void SafetyMonitor::checkMains(const SafetyInputs& in) {
    if (in.mainsPulses != _lastPulses) {
        _lastPulses = in.mainsPulses;
        _lastPulseMs = in.nowMs;
        _mainsOk = true;
    } else if (in.nowMs - _lastPulseMs > MAINS_LOST_MS) {
        _mainsOk = false;
    }
}

void SafetyMonitor::checkHeaterOff(const TemperatureData& t, const SafetyInputs& in) {
    if (in.heaterDuty > 0.0f) {
        _heaterOff = false;
        return;
    }
    if (!_heaterOff) {
        _heaterOff = true;
        _offSinceMs = in.nowMs;
    }
    if (t.fault)
        return;

    const float temp = fmaxf(t.tc1, t.tc2);
    if (_stuck) {
        // Released only by real cooling, for example after mains power was disconnected
        _stuckPeak = fmaxf(_stuckPeak, temp);
        if (temp > _stuckPeak - STUCK_RELEASE_DROP_C)
            return;
        _stuck = false;
        _offRefTemp = temp;
        _offRefMs = in.nowMs;
        return;
    }

    const bool settling = in.nowMs - _offSinceMs < STUCK_SETTLE_MS;
    if (settling || temp < _offRefTemp || in.nowMs - _offRefMs > STUCK_WINDOW_MS) {
        _offRefTemp = temp;
        _offRefMs = in.nowMs;
    } else if (temp - _offRefTemp >= STUCK_RISE_C) {
        _stuck = true;
        _stuckPeak = temp;
    }
}

bool SafetyMonitor::checkNoHeating(const TemperatureData& t, const SafetyInputs& in) {
    if (!in.active || t.fault || in.heaterDuty < NO_HEATING_MIN_DUTY) {
        _fullPower = false;
        return false;
    }

    const float temp[2] = {t.tc1, t.tc2};
    if (_fullPower) {
        // Each sensor must respond, so that one detached sensor is not hidden by the other
        const bool risen = temp[0] - _fullRefTemp[0] >= NO_HEATING_RISE_C &&
                           temp[1] - _fullRefTemp[1] >= NO_HEATING_RISE_C;
        if (!risen) {
            if (in.nowMs - _fullRefMs < NO_HEATING_WINDOW_MS)
                return false;
            for (int i = 0; i < 2; i++) {
                // A hot oven may be at the limit of its power, so there only a drop counts
                const float needed =
                    _fullRefTemp[i] < NO_HEATING_HOT_C ? NO_HEATING_RISE_C : -NO_HEATING_HOT_DROP_C;
                if (temp[i] - _fullRefTemp[i] < needed)
                    return true;
            }
        }
    }

    _fullPower = true;
    _fullRefMs = in.nowMs;
    _fullRefTemp[0] = temp[0];
    _fullRefTemp[1] = temp[1];
    return false;
}

const char* stopReasonText(StopReason reason) {
    switch (reason) {
        case STOP_RESTART:
            return "Controller restarted";
        case STOP_BUTTON:
            return "E-STOP pressed";
        case STOP_SENSOR:
            return "Sensor fault";
        case STOP_MAINS_SIGNAL:
            return "No mains signal";
        case STOP_NO_HEATING:
            return "Temperature not rising";
        case STOP_TOO_SLOW:
            return "Temperature not reached";
        case STOP_OVERTEMP:
            return "Over-temperature";
        case STOP_HEATER_STUCK:
            return "HEATER STUCK ON";
        default:
            return "Stopped";
    }
}
