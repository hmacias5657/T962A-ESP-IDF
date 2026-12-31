#pragma once

#include <stdint.h>

enum BuzzerPattern : uint8_t {
    BUZZER_NONE = 0,
    BUZZER_STAGE_CHANGE,
    BUZZER_CYCLE_COMPLETE,
    BUZZER_ERROR,
    BUZZER_ESTOP_ALARM,
    BUZZER_BUTTON_CLICK
};

class Buzzer {
public:
    Buzzer();
    void init();
    void play(BuzzerPattern pattern);
    void update();
    void stop();
    bool isPlaying() const;

private:
    // play() may be called by either task, update() by the UI task
    volatile BuzzerPattern _activePattern;
    volatile uint32_t _patternStart;
    uint32_t getMillis() const;
    void setOutput(bool on);
};
