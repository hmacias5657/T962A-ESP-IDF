#include "RecipeCalibration.h"
#include "AITuner.h"
#include "ProfileEngine.h"
#include "RecipeRecord.h"
#include <cmath>

void calibratedTimes(const ReflowRecipe& recipe, const float* heatRates, int& outNewRamp,
                     int& outNewReflow) {
    outNewRamp = recipe.rampTimeSec;
    outNewReflow = recipe.reflowTimeSec;
    float soak = recipe.soakTemp;
    float peak = recipe.peakTemp;
    float ambient = 25.0f;
    int rampZone = tempBand(ProfileEngine::rampTarget(recipe));
    int soakZone = tempBand(soak);
    int peakZone = tempBand(peak);

    float rampSum = 0.0f;
    int rampCnt = 0;
    for (int z = 0; z <= rampZone && z < PID_ZONES; z++) {
        if (heatRates[z] > 0.0f) {
            rampSum += heatRates[z];
            rampCnt++;
        }
    }
    if (rampCnt > 0) {
        float avg = rampSum / rampCnt;
        float range = ProfileEngine::rampTarget(recipe) - ambient;
        if (range > 0.0f && avg > 0.0f) {
            outNewRamp = (int)lroundf(range / avg * CALIB_SAFETY_MARGIN);
            if (outNewRamp < 5)
                outNewRamp = 5;
        }
    }

    float reflSum = 0.0f;
    int reflCnt = 0;
    for (int z = soakZone; z <= peakZone && z < PID_ZONES; z++) {
        if (heatRates[z] > 0.0f) {
            reflSum += heatRates[z];
            reflCnt++;
        }
    }
    if (reflCnt > 0) {
        float avg = reflSum / reflCnt;
        float range = peak - soak;
        if (range > 0.0f && avg > 0.0f) {
            outNewReflow = (int)lroundf(range / avg * CALIB_SAFETY_MARGIN);
            if (outNewReflow < 5)
                outNewReflow = 5;
        }
    }
}

void applyNewerCalibration(ReflowRecipe& recipe, const CalibData& calib, uint32_t calibSeq) {
    if (recipe.tuneSeq < calibSeq) {
        AITuner::applyCalibration(recipe, calib);
        recipe.tuneSeq = calibSeq;
    }
}

void calibrateRecipes(ReflowRecipe* recipes, int count, const CalibData& calib, uint32_t calibSeq) {
    for (int i = 0; i < count; i++) {
        int ramp, reflow;
        calibratedTimes(recipes[i], calib.heatRate, ramp, reflow);
        recipes[i].rampTimeSec = (uint16_t)ramp;
        recipes[i].reflowTimeSec = (uint16_t)reflow;
        AITuner::applyCalibration(recipes[i], calib);
        recipes[i].tuneSeq = calibSeq;
        sanitizeRecipe(recipes[i]);
    }
}
