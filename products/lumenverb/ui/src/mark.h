// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>
#include <numbers>

namespace ap::ui {

// Lumenverb's mark, drawn constant for constant with brand/build.py:
// outer chamber ring (r=153, stroke=28) in full ink, offset inner shutter iris (dx=+24, dy=-12, r=82,
// stroke=23.8) in faded ink, and crisp focal lumenverb blade ((-72,+58) -> (+18,-54), stroke=22.96) in full ink.
// Centred at (cx, cy); the 334-unit square is 20 * scale pixels across.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float stroke = 28.0f * k;
    const float outerR = 153.0f * k;
    const float innerR = 82.0f * k;
    const float ix = cx + 24.0f * k;
    const float iy = cy - 12.0f * k;

    const auto drawRing = [&](float rx, float ry, float r, float w, unsigned col) {
        constexpr int kSteps = 40;
        visage::Path ring;
        for (int i = 0; i <= kSteps; ++i) {
            const float a = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(kSteps);
            const float px = rx + r * std::cos(a);
            const float py = ry + r * std::sin(a);
            if (i == 0)
                ring.moveTo(px, py);
            else
                ring.lineTo(px, py);
        }
        ring.close();
        canvas.setColor(col);
        canvas.stroke(ring, 0.0f, 0.0f, clipW, clipH, w, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };

    drawRing(cx, cy, outerR, stroke, ink);
    drawRing(ix, iy, innerR, stroke * 0.85f, faded);

    canvas.setColor(ink);
    canvas.segment(cx - 72.0f * k, cy + 58.0f * k, cx + 18.0f * k, cy - 54.0f * k, stroke * 0.82f, true);
}

} // namespace ap::ui
