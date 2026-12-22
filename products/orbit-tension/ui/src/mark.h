// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>
#include <numbers>

namespace co::ui {

// Orbit Tension's mark, drawn constant for constant with brand/build.py:
// two opposing logarithmic spiral arms curving around a central orbital core.
// Centred at (cx, cy); the 334-unit square is 20 * scale pixels across.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float stroke = 26.0f * k;
    const float rInner = 34.0f * k;
    const float rOuter = 152.0f * k;
    constexpr int kSteps = 24;
    constexpr float kSweep = 1.25f * std::numbers::pi_v<float>;

    const auto drawArm = [&](float angleOffset, float w, unsigned col) {
        visage::Path arm;
        for (int i = 0; i <= kSteps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kSteps);
            const float theta = angleOffset + t * kSweep;
            const float r = rInner + (rOuter - rInner) * std::pow(t, 1.15f);
            const float px = cx + r * std::cos(theta);
            const float py = cy + r * std::sin(theta);
            if (i == 0)
                arm.moveTo(px, py);
            else
                arm.lineTo(px, py);
        }
        canvas.setColor(col);
        canvas.stroke(arm, 0.0f, 0.0f, clipW, clipH, w, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };

    drawArm(-0.35f * std::numbers::pi_v<float>, stroke, ink);
    drawArm(0.65f * std::numbers::pi_v<float>, stroke * 0.86f, faded);

    visage::Path core;
    const float coreR = 26.0f * k;
    constexpr int kCoreSteps = 24;
    for (int i = 0; i <= kCoreSteps; ++i) {
        const float a = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(kCoreSteps);
        const float px = cx + coreR * std::cos(a);
        const float py = cy + coreR * std::sin(a);
        if (i == 0)
            core.moveTo(px, py);
        else
            core.lineTo(px, py);
    }
    core.close();
    canvas.setColor(ink);
    canvas.stroke(core, 0.0f, 0.0f, clipW, clipH, stroke * 0.72f, visage::Path::Join::Round,
                  visage::Path::EndCap::Round);
}

} // namespace co::ui
