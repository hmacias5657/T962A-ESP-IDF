#pragma once

#include "SharedData.h"
#include "Config.h"
#include <stdint.h>
#include "u8g2.h"

class DisplayRenderer {
public:
    DisplayRenderer();
    void init();
    void splash(const char* version, float lineFreqHz);
    void renderMainMenu(int cursor);
    void renderRunning(const ThermalTelemetry& telemetry, const char* hint);
    void renderLivePlot(const float* history, uint32_t count, float setpoint, const char* hint);
    void renderRecipeList(const ReflowRecipe* recipes, int count, int selected);
    void renderRecipeEdit(const ReflowRecipe& recipe, int field);
    void renderSettings(const SystemSettings& settings, int field);
    void renderBakeSetup(const BakeSettings& bake, int field);
    void renderOffsets(const SystemSettings& settings, const TemperatureData& temps, int field);
    void renderRecipeActions(const char* name, int cursor);
    void renderRename(const char* name, int position);
    void renderDeleteRecipe(const char* name);
    void renderCalibSubmenu(int cursor);
    void renderCalibTestRunning(bool isCooling, int zone, float temp, float maxRate, float curRate,
                                uint32_t elapsedSec, const float* history, uint32_t historyCount);
    void renderCalibTestResults(int oldRamp, int newRamp, int oldReflow, int newReflow,
                                const float* heatRates, const float* coolRates,
                                uint32_t heatDeadTimeMs, uint32_t coolDeadTimeMs, int recipeCount);
    void renderCalibInfo(int recipeIdx, int recipeCount, const ReflowRecipe* recipes,
                         const float* heatRates, const float* coolRates, uint32_t heatDeadTimeMs,
                         uint32_t coolDeadTimeMs, int page);
    void renderEstop(const char* reason, const char* line1, const char* line2,
                     const TemperatureData& temps);
    void renderMessage(const char* msg);
    void setUseFahrenheit(bool useF) {
        _useFahrenheit = useF;
    }
    void clear();

private:
    float toDisplayUnit(float tempC) const;
    float toDisplayRate(float rateCPerS) const;
    const char* unitSuffix() const;
    const char* rateSuffix() const;
    void drawProgressBar(int x, int y, int w, int h, float pct);
    void drawTempGraph(const float* history, uint32_t count, float setpoint);
    void drawRates(int y, const char* label, const float* rates);
    void drawDelays(int y, uint32_t heatMs, uint32_t coolMs);
    void drawRecipeName(int y, int index, int count, const char* name);
    void drawMenuText(int line, const char* text, bool selected);
    u8g2_t _display;
    char _buf[64];
    bool _useFahrenheit;
};
