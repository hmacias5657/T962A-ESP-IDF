#pragma once

#include <stdint.h>

enum BuzzerPattern : uint8_t { BUZZER_NONE = 0, BUZZER_CYCLE_COMPLETE, BUZZER_ESTOP_ALARM };

class Buzzer {
public:
    Buzzer();
    void init();
    void play(BuzzerPattern pattern);
    void update();
    void stop();
    bool isPlaying() const;

private:
    BuzzerPattern _activePattern;
    uint32_t _patternStart;
    uint32_t getMillis() const;
    void setOutput(bool on);
};
