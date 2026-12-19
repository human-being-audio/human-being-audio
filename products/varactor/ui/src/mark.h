// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>

namespace vr::ui {

// Varactor's circular CdS vactrol halo + 3-pleat wavefolder mark, drawn constant-for-constant with brand/build.py
// inside a 334-unit square rendered 20 * scale pixels across, centred at (cx, cy).
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto mx = [&](float u) { return ox + u * k; };
    const auto my = [&](float v) { return oy + v * k; };

    constexpr float kPi = 3.14159265f;
    const float stroke = 26.0f * k;
    const float inner = 18.0f * k;
    const float c = 167.0f;
    const float ringR = 130.0f;
    const float leftX = 36.0f;
    const float rightX = 334.0f - 36.0f;
    const float dotR = 17.5f * k;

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

    // Concentric CdS photocell rings & diode axis in stepped-back ink
    canvas.setColor(faded);
    drawCircle(ringR, inner);
    drawCircle(ringR * 0.64f, inner * 0.78f);
    canvas.segment(mx(leftX), my(c), mx(rightX), my(c), inner * 0.65f, true);

    // Zero-anchored Buchla 3-pleat wavefolder path & diode contact nodes in full ink
    visage::Path pleat;
    constexpr int kSteps = 32;
    const float x0 = leftX + 10.0f;
    const float x1 = rightX - 10.0f;
    for (int i = 0; i <= kSteps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSteps);
        const float x = x0 + (x1 - x0) * t;
        const float env = std::sin(kPi * t);
        const float y = c - 96.0f * std::sin(4.0f * kPi * t) * (0.45f + 0.55f * env);
        if (i == 0)
            pleat.moveTo(mx(x), my(y));
        else
            pleat.lineTo(mx(x), my(y));
    }
    canvas.setColor(ink);
    canvas.stroke(pleat, 0.0f, 0.0f, clipW, clipH, stroke, visage::Path::Join::Round, visage::Path::EndCap::Round);
    canvas.circle(mx(x0) - dotR, my(c) - dotR, 2.0f * dotR);
    canvas.circle(mx(x1) - dotR, my(c) - dotR, 2.0f * dotR);
    const float cR = dotR * 0.72f;
    canvas.circle(mx(c) - cR, my(c) - cR, 2.0f * cR);
}

} // namespace vr::ui
