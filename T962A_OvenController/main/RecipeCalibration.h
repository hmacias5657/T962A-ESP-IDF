#pragma once

#include "SharedData.h"
#include "CalibrationTest.h"
#include <stdint.h>

// Ramp and reflow times that the oven can follow, from its measured heating rates
void calibratedTimes(const ReflowRecipe& recipe, const float* heatRates, int& outNewRamp,
                     int& outNewReflow);
// Sets the gains from the calibration, unless the recipe was already set or tuned after it
void applyNewerCalibration(ReflowRecipe& recipe, const CalibData& calib, uint32_t calibSeq);
// Sets times and gains of all recipes
void calibrateRecipes(ReflowRecipe* recipes, int count, const CalibData& calib, uint32_t calibSeq);
