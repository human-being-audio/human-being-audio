// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>
#include <numbers>

namespace dp::ui {

// Diptych's mark, drawn as brand/build.py draws it, constant for constant: two arched panels hinged side by side,
// their ink touching the square, the first in `ink` and the second stepped back in `faded`, as Filter 2 stands
// behind Filter 1. Centred at (cx, cy); the mark's 334-unit square is 20 * scale pixels across.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    constexpr int kArchSteps = 16;
    const float k = 20.0f * scale / 334.0f;
    const float stroke = 30.0f * k, panel = 131.0f * k, hinge = 12.0f * k;
    const float half = 167.0f * k, arch = panel * 0.5f;
    const float top = cy - half + stroke * 0.5f, bottom = cy + half - stroke * 0.5f;
    float left = cx - half + stroke * 0.5f;
    for (const unsigned colour : {ink, faded}) {
        visage::Path frame;
        frame.moveTo(left, bottom);
        for (int i = 0; i <= kArchSteps; ++i) { // the arch, left to right over the top
            const float a = std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(kArchSteps);
            frame.lineTo(left + arch - arch * std::cos(a), top + arch - arch * std::sin(a));
        }
        frame.lineTo(left + panel, bottom);
        frame.close();
        canvas.setColor(colour);
        canvas.stroke(frame, 0.0f, 0.0f, clipW, clipH, stroke, visage::Path::Join::Round, visage::Path::EndCap::Round);
        left += panel + stroke + hinge;
    }
}

} // namespace dp::ui
