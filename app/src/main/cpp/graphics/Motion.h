#pragma once
#include <cmath>
#include <cstdint>

namespace bl::graphics {

struct Motion {
    uintptr_t object = 0;
    uint32_t tick = 0;
    int type = 0;
    float x = 0, y = 0, dx = 0, dy = 0;

    void sample(uint32_t step, uintptr_t key, int kind, float px, float py) {
        if (tick == step && key == object && type == kind) return;
        dx = x - px;
        dy = y - py;
        if (step - tick != 1 || key != object || type != kind || !(dx * dx + dy * dy <= 4096.f))
            dx = dy = 0;
        x = px;
        y = py;
        object = key;
        type = kind;
        tick = step;
    }
};

struct DrawClock {
    uint32_t tick = 0, draws = 0, ticks = 0;
    double last = 0, period = 0;
    bool active = false;

    void update(double now) {
        ++tick;
        period = now - last;
        last = now;
        if (period <= 0 || period > 0.05) {
            active = false;
            draws = ticks = 0;
            ++tick;
        } else if (++ticks == 30) {
            active = draws >= 34;
            draws = ticks = 0;
        }
    }

    float remaining(double now) {
        ++draws;
        const double elapsed = now - last;
        if (!active || elapsed < 0 || elapsed >= period) return 0;
        return static_cast<float>(1 - elapsed / period);
    }
};

}
