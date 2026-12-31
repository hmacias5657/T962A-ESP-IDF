#pragma once

#include "SharedData.h"
#include "CalibrationTest.h"
#include <stdint.h>

// Everything that is kept in flash. Owned by the UI task.
struct OvenData {
    SystemSettings settings;
    ReflowRecipe recipes[MAX_RECIPES];
    int32_t recipeCount;
    CalibData calib;
    uint32_t calibSeq; // increases with each saved calibration
};

// These return nullptr, or a message for the display if something went wrong
const char* loadData(OvenData& data);
const char* saveSettings(const OvenData& data); // settings and recipes
const char* saveCalibration(const CalibData& calib);
