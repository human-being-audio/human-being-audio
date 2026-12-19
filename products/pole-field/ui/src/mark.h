// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>
#include <numbers>

namespace pf::ui {

// Pole Field's mark, drawn as brand/build.py draws it, constant for constant: the z-plane's unit circle as
// the rim (its ink touching the square), one conjugate pair of poles (crosses) out near the rim close round
// from the real axis, and one conjugate pair of zeros (small rings) further round, each pair mirrored about
// the real axis. Centred at (cx, cy); the mark's 334-unit square is 20 * scale pixels across. The mark has
// no stepped-back part, so `faded` is unused; it keeps the shape every studio mark is drawn with.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink,
                     [[maybe_unused]] unsigned faded, float clipW, float clipH) {
    constexpr float kDegrees = std::numbers::pi_v<float> / 180.0f;
    constexpr float kPoleAngle = 40.0f * kDegrees, kPoleRadius = 0.54f; // of the rim
    constexpr float kZeroAngle = 118.0f * kDegrees, kZeroRadius = 0.55f;
    const float k = 20.0f * scale / 334.0f;
    const float stroke = 30.0f * k, rim = (167.0f - 15.0f) * k;
    const float glyph = 24.0f * k, cross = 20.0f * k, ring = 26.0f * k;

    canvas.setColor(ink);
    canvas.ring(cx - rim - stroke * 0.5f, cy - rim - stroke * 0.5f, 2.0f * rim + stroke, stroke);

    visage::Path poles;
    for (const float side : {1.0f, -1.0f}) { // above and below the real axis
        const float x = cx + kPoleRadius * rim * std::cos(kPoleAngle);
        const float y = cy - side * kPoleRadius * rim * std::sin(kPoleAngle);
        poles.moveTo(x - cross, y - cross);
        poles.lineTo(x + cross, y + cross);
        poles.moveTo(x + cross, y - cross);
        poles.lineTo(x - cross, y + cross);

        const float zx = cx + kZeroRadius * rim * std::cos(kZeroAngle);
        const float zy = cy - side * kZeroRadius * rim * std::sin(kZeroAngle);
        canvas.ring(zx - ring - glyph * 0.5f, zy - ring - glyph * 0.5f, 2.0f * ring + glyph, glyph);
    }
    canvas.stroke(poles, 0.0f, 0.0f, clipW, clipH, glyph, visage::Path::Join::Round, visage::Path::EndCap::Round);
}

} // namespace pf::ui
