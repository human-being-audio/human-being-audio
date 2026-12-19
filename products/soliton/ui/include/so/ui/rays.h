// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "so/spectrum.h"

#include <algorithm>
#include <cmath>

namespace so::ui {

// Drawing and picking use the same coordinates, measured from the lower left.
struct RayField {
    const PartialFrame& frame;
    float width, height, prism, advection;

    struct Ray {
        float base, tip, bend, power;
        float x(float t) const { return std::lerp(base, tip, t) + 4.f * t * (1.f - t) * bend; }
    };

    float line(float ratio) const { return width * std::clamp(std::log2(std::max(1.f, ratio)) / 9.f, 0.f, 1.f); }

    Ray ray(std::size_t i) const {
        const float a = frame.harmonics[i];
        if (a < .0001f)
            return {};
        const float power = std::clamp((20.f * std::log10(a) + 80.f) / 86.f, 0.f, 1.f);
        const float base = line(static_cast<float>(i + 1));
        const float bend = i == 0 ? 0.f : (width * prism - base) * (.11f + .30f * advection) * power;
        return {base, line(frame.frequencyHz[i] / frame.fundamentalHz), bend, power};
    }

    int nearest(float x, float y, float radius) const {
        int hit = -1;
        float best = radius * radius;
        for (std::size_t i = 0; i < frame.count; ++i) {
            const auto r = ray(i);
            const float h = r.power * height;
            if (h <= 0.f || y > h + radius)
                continue;
            const float t = std::clamp(y / h, 0.f, 1.f);
            const float dx = x - r.x(t), dy = y - h * t;
            const float distance = dx * dx + dy * dy;
            if (distance < best) {
                best = distance;
                hit = static_cast<int>(i);
            }
        }
        return hit;
    }
};

} // namespace so::ui
