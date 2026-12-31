#pragma once

#include "Config.h"
#include "SharedData.h"
#include <stdint.h>
#include <cstdint>
#include "esp_attr.h"

class BresenhamPID {
public:
    BresenhamPID();
    void init();
    void setGains(const PidGains& gains);
    void setCoolingGains(const PidGains& gains);
    void setSetpoint(float setpoint);
    // Heater and cooling are never on together. Cooling starts COOLING_DEADBAND_C above setpoint.
    float compute(float input, float dt, bool allowHeating = true, bool allowCooling = true);
    void setFeedforward(float ff);
    void setRawHeaterPower(float power);
    void setRawCoolingPower(float power);
    float getOutput() const;
    float getCoolingOutput() const;
    // Turns both outputs off and keeps them off until clearEmergencyStop().
    void emergencyStop();
    // Call only when the user acknowledges the stop. Outputs stay off until set again.
    void clearEmergencyStop();
    bool isEstopped() const;
    // Turns both outputs off now, without latching.
    void outputsOff();
    // Clears controller state and turns outputs off. Does not release an emergency stop.
    void reset();
    void resetIntegral();
    float getIntegral() const;

    static void handleZeroCrossing(void* arg);

    static void measureLineFrequency();
    static uint32_t getHalfCycleUs();
    // Half-cycle time from the time between the first and last of several pulses. Returns 0 if it
    // does not match a 50 or 60 Hz supply.
    static uint32_t halfCycleFromPulses(int64_t elapsedUs, int pulses);
    static float getLineFrequency();
    static uint32_t getPidIntervalMs();
    // Running count of mains half-cycles, used to notice a lost signal
    static uint32_t getZeroCrossCount();
    // Duty in use now (0..1), including zero after a stop
    static float getHeaterDuty();

private:
    float _kp, _ki, _kd;
    float _ckp, _cki, _ckd;
    float _setpoint;
    float _integral;
    float _prevError;
    float _heaterOutput;
    float _coolingOutput;
    float _feedforward;
    float _dFiltered;

    // Returns false, with both duties at zero, while an emergency stop is active.
    static bool applyDuties(float heater, float cooling);
    static void forceOutputsOffLocked();

    static volatile bool _estopped;

    static volatile int _zcCount;
    static volatile uint32_t _zcTotal;
    static volatile int _heaterOnCycles;
    static volatile int _coolingOnCycles;
    static volatile bool _zcFlag;

    static volatile bool _measureDone;
    static volatile uint32_t _measuredHalfCycleUs;
    static volatile int _measureCount;
    static volatile int64_t _measureFirstTime;
};
