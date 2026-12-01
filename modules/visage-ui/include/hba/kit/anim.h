// SPDX-License-Identifier: GPL-3.0-or-later
// Small frame-rate independent motion helpers. Everything that moves in the editor goes through
// one of these so the feel is consistent: quick to respond, soft to settle, never bouncy by accident.
#pragma once

#include <algorithm>
#include <cmath>

namespace hba::kit {

// Exponential approach with a half-life. Good for hover fades and anything that must never overshoot.
struct Smooth {
    float value = 0.0f;
    float target = 0.0f;

    void snap(float v) { value = target = v; }

    // Returns true while still visibly moving.
    bool step(float dt, float halfLifeSeconds, float epsilon = 0.0015f) {
        const float k = halfLifeSeconds > 0.0f ? 1.0f - std::exp2(-dt / halfLifeSeconds) : 1.0f;
        value += (target - value) * k;
        if (std::abs(target - value) < epsilon) {
            const bool moved = value != target;
            value = target;
            return moved;
        }
        return true;
    }
};

// Damped spring. `response` is roughly the settle time in seconds; `damping` 1 is critical,
// a little under 1 gives the faint overshoot that makes a control feel physical.
struct Spring {
    float value = 0.0f;
    float velocity = 0.0f;
    float target = 0.0f;

    void snap(float v) {
        value = target = v;
        velocity = 0.0f;
    }

    bool step(float dt, float response = 0.22f, float damping = 0.86f, float epsilon = 0.0008f) {
        const float omega = 6.2831853f / std::max(response, 0.02f);
        float remaining = std::clamp(dt, 0.0f, 0.1f);
        while (remaining > 0.0f) { // sub-step so a slow frame cannot blow the integration up
            const float h = std::min(remaining, 1.0f / 240.0f);
            const float accel = omega * omega * (target - value) - 2.0f * damping * omega * velocity;
            velocity += accel * h;
            value += velocity * h;
            remaining -= h;
        }
        if (std::abs(target - value) < epsilon && std::abs(velocity) < epsilon * 8.0f) {
            const bool moved = value != target;
            snap(target);
            return moved;
        }
        return true;
    }
};

inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float smoothstep(float t) {
    const float u = std::clamp(t, 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

} // namespace hba::kit
