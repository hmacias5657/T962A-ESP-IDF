#pragma once

#include "SharedData.h"
#include <stdint.h>

// Limits all recipe temperatures to MIN_SETPOINT_C..MAX_SETPOINT_C
void clampRecipeTemps(ReflowRecipe& recipe);

class ProfileEngine {
public:
    ProfileEngine();
    void loadRecipe(const ReflowRecipe& recipe);
    // Starts the run clock
    void start(int64_t nowUs, uint32_t maxWaitSec);
    // Advances the clock, unless the oven is too far behind. Call once per control step.
    void update(int64_t nowUs, float temp);
    uint32_t elapsedSec() const;
    // Ends heating and goes straight to cooldown
    void abort();
    bool wasAborted() const;
    bool isWaiting() const;
    bool waitedTooLong() const;
    // Stage of the running profile, including a wait for the peak temperature
    ReflowStage currentStage(float temp) const;
    float getSetpoint(uint32_t elapsedSec) const;
    float getRampRate(uint32_t elapsedSec) const;
    ReflowStage getStage(uint32_t elapsedSec) const;
    // As above, but stays in cooldown while the oven is still hot, for a limited time
    ReflowStage getStage(uint32_t elapsedSec, float temp) const;
    // Temperature at the end of the first ramp
    static float rampTarget(const ReflowRecipe& recipe);
    uint32_t getTotalDuration() const;
    const ReflowRecipe* getRecipe() const;

private:
    ReflowRecipe _recipe;
    bool _loaded;
    int64_t _lastUs;
    int64_t _elapsedUs;
    int64_t _waitedUs;
    int64_t _maxWaitUs;
    bool _waiting;
    bool _waitingForPeak;
    bool _aborted;
    float interpolate(float t, float t0, float t1, float v0, float v1) const;
};
