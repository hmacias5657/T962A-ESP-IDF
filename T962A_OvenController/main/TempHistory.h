#pragma once

#include <string.h>

// The most recent temperatures for the graph, oldest first
class TempHistory {
public:
    static const int CAPACITY = 120; // slightly more than the graph is wide

    void clear() {
        _count = 0;
    }
    void push(float temp) {
        if (_count == CAPACITY) {
            memmove(_data, _data + 1, sizeof(float) * (CAPACITY - 1));
            _data[CAPACITY - 1] = temp;
        } else {
            _data[_count] = temp;
            _count = _count + 1;
        }
    }
    const float* data() const {
        return _data;
    }
    int count() const {
        return _count;
    }

private:
    float _data[CAPACITY] = {};
    volatile int _count = 0;
};
