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
    void start(int64_t nowUs);
    uint32_t elapsedSec(int64_t nowUs) const;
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
    int64_t _startUs;
    float interpolate(float t, float t0, float t1, float v0, float v1) const;
};
