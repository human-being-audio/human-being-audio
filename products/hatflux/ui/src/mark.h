// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>

namespace ss::ui {

// Hatflux's circular lathed cymbal rings + twin vibrating hatflux crossbars & 3 rattle beads,
// drawn constant-for-constant with brand/build.py inside a 334-unit square rendered 20 * scale pixels across.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto mx = [&](float u) { return ox + u * k; };
    const auto my = [&](float v) { return oy + v * k; };

    constexpr float kPi = 3.14159265f;
    const float c = 167.0f;
    const float outerR = 132.0f;
    const float midR = 92.0f;
    const float bellR = 38.0f;
    const float stroke = 24.0f * k;
    const float inner = 16.0f * k;
    const float barSpan = 104.0f;
    const float beadR = 15.0f * k;

    auto drawCircle = [&](float r, float widthPx) {
        visage::Path ring;
        constexpr int kSegs = 28;
        for (int i = 0; i <= kSegs; ++i) {
            const float a = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(kSegs);
            const float x = mx(c + r * std::cos(a));
            const float y = my(c + r * std::sin(a));
            if (i == 0)
                ring.moveTo(x, y);
            else
                ring.lineTo(x, y);
        }
        canvas.stroke(ring, 0.0f, 0.0f, clipW, clipH, widthPx, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };

    // Concentric lathed bronze cymbal rings in stepped-back ink
    canvas.setColor(faded);
    drawCircle(outerR, inner);
    drawCircle(midR, inner * 0.72f);

    // Central cymbal bell dome + twin hatflux crossbars & rattle beads in full ink
    canvas.setColor(ink);
    drawCircle(bellR, stroke * 0.85f);
    canvas.segment(mx(c - barSpan), my(c - 44.0f), mx(c + barSpan), my(c - 44.0f), stroke * 0.76f, true);
    canvas.segment(mx(c - barSpan), my(c + 44.0f), mx(c + barSpan), my(c + 44.0f), stroke * 0.76f, true);

    canvas.circle(mx(c - 64.0f) - beadR, my(c - 44.0f) - beadR, 2.0f * beadR);
    canvas.circle(mx(c + 64.0f) - beadR, my(c + 44.0f) - beadR, 2.0f * beadR);
    const float cBead = beadR * 0.86f;
    canvas.circle(mx(c) - cBead, my(c) - cBead, 2.0f * cBead);
}

} // namespace ss::ui
