#pragma once

#include <stdint.h>
#include "driver/gpio.h"

struct Button {
    gpio_num_t pin;
    bool lastState;
    bool currentState;
    uint32_t lastDebounceTime;
    bool pressed;
    uint32_t repeatAt; // time of the next repeated press while the key is held
    bool repeating;
};

class ButtonDebouncer {
public:
    ButtonDebouncer();
    void init();
    void update();
    bool isPressed(gpio_num_t pin) const;
    bool anyPressed() const;
    void clearPress(gpio_num_t pin);
    void clearAllPresses();

private:
    static const int NUM_BUTTONS = 6;
    Button _buttons[NUM_BUTTONS];
    static const uint32_t DEBOUNCE_DELAY_MS = 50;
    static const uint32_t REPEAT_DELAY_MS = 500;
    static const uint32_t REPEAT_PERIOD_MS = 100;
    uint32_t getMillis() const;
};
