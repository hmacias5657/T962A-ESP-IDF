#pragma once

#include "SharedData.h"
#include <stddef.h>
#include <stdint.h>

// A recipe as stored in flash: one record with a version and a checksum, so that damaged or
// incomplete data is noticed. Increase the version when the layout changes.
#define RECIPE_RECORD_VERSION 1

struct __attribute__((packed)) RecipeRecord {
    uint8_t version;
    char name[MAX_RECIPE_NAME_LEN];
    float temps[3];    // preheat, soak, peak
    uint16_t times[4]; // ramp, soak, reflow, hold
    uint8_t fineTune;
    uint32_t tuneSeq;
    float heater[PID_ZONES][3]; // kp, ki, kd
    float cooling[PID_ZONES][3];
    uint32_t crc; // of everything before it
};

void encodeRecipe(const ReflowRecipe& recipe, RecipeRecord& record);
// Returns false, without changing recipe, if the data is damaged or has another version
bool decodeRecipe(const RecipeRecord& record, size_t length, ReflowRecipe& recipe);
// Brings all values into the range that the editor allows. Unusable gains become the defaults.
void sanitizeRecipe(ReflowRecipe& recipe);
void sanitizeSettings(SystemSettings& settings);
