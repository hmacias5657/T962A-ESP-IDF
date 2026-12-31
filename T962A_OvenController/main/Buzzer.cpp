#include "Buzzer.h"
#include "Config.h"
#include "esp_timer.h"
#include "driver/gpio.h"

Buzzer::Buzzer() : _activePattern(BUZZER_NONE), _patternStart(0) {}

void Buzzer::init() {
    gpio_set_direction(PIN_BUZZER, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_BUZZER, 0);
}

void Buzzer::play(BuzzerPattern pattern) {
    _activePattern =
        BUZZER_NONE; // so that update() never combines the old start with the new pattern
    _patternStart = getMillis();
    _activePattern = pattern;
}

void Buzzer::update() {
    // Time of each beep and pause, and total length. 0 = until stop() is called.
    uint32_t beepMs = 0;
    uint32_t lengthMs = 0;
    const BuzzerPattern pattern = _activePattern;
    switch (pattern) {
        case BUZZER_BUTTON_CLICK:
            beepMs = 50;
            lengthMs = 50;
            break;
        case BUZZER_STAGE_CHANGE:
            beepMs = 200;
            lengthMs = 200;
            break;
        case BUZZER_CYCLE_COMPLETE:
            beepMs = 200;
            lengthMs = 2000;
            break;
        case BUZZER_ERROR:
            beepMs = 300;
            lengthMs = 3000;
            break;
        case BUZZER_ESTOP_ALARM:
            beepMs = 100;
            break;
        default:
            return;
    }

    const uint32_t elapsed = getMillis() - _patternStart;
    if (lengthMs != 0 && elapsed >= lengthMs) {
        setOutput(false);
        if (_activePattern == pattern)
            _activePattern = BUZZER_NONE;
        return;
    }
    setOutput((elapsed / beepMs) % 2 == 0);
}

void Buzzer::stop() {
    _activePattern = BUZZER_NONE;
    setOutput(false);
}

bool Buzzer::isPlaying() const {
    return _activePattern != BUZZER_NONE;
}

void Buzzer::setOutput(bool on) {
    gpio_set_level(PIN_BUZZER, on ? 1 : 0);
}

uint32_t Buzzer::getMillis() const {
    return (uint32_t)(esp_timer_get_time() / 1000);
}
