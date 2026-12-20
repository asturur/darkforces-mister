#pragma once
#include <TFE_Input/input.h>

// Use display pixels for both ImGui and Dark Forces. Each native menu
// converts the coordinates to its own virtual framebuffer.
namespace PinedraPad {
struct Pointer {
    enum Target { Off, Native, Frontend };
    Target target = Off;
    float x = 0, y = 0;
    bool active = false, moved = false;
    bool pressed = false, down = false, nativeInput = false;

    void begin(Target next, int width, int height) {
        // Keep menu mouse input out of the gameplay action mapper.
        nativeInput = false;
        moved = false;
        if (next != target) {
            target = next;
            x = width * .5f;
            y = height * .5f;
            active = next == Frontend;
            pressed = down = false;
        }
    }

    void click(bool held) {
        if (held) {
            active = true;
            pressed = true;
        }
        down = held;
    }

    void update(float dx, float dy, float dt, int width, int height) {
        // Radial dead zone, then a soft precision range near the center.
        const float radius = sqrtf(dx*dx + dy*dy);
        constexpr float dead = .20f;
        if (radius <= dead) return;
        const float amount = (fminf(radius, 1.f) - dead) / (1.f - dead);
        const float speed = width * amount * (.18f + .82f * amount);
        const float scale = speed * fminf(dt, .05f) / radius;
        x = fminf(width-1, fmaxf(0, x + dx * scale));
        y = fminf(height-1, fmaxf(0, y - dy * scale));
        moved = active = true;
    }
};

inline Pointer& pointer() {
    static Pointer instance;
    return instance;
}
}
