// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>

namespace ct::ui {

// Catenary's suspended hyperbolic arch & harmonic nodal wave mark, drawn constant-for-constant with brand/build.py
// inside a 334-unit square rendered 20 * scale pixels across, centred at (cx, cy).
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto mx = [&](float u) { return ox + u * k; };
    const auto my = [&](float v) { return oy + v * k; };

    const float stroke = 26.0f * k;
    const float inner = 19.0f * k;
    const float leftX = 36.0f;
    const float rightX = 334.0f - 36.0f;
    const float topY = 74.0f;
    const float botY = 268.0f;
    const float c = 167.0f;
    const float dotR = 18.0f * k;
    const float kShape = 1.65f;
    const float denom = std::cosh(kShape) - 1.0f;

    auto buildCatenary = [&](float yAnchor, float sag) {
        visage::Path path;
        constexpr int kSteps = 20;
        for (int i = 0; i <= kSteps; ++i) {
            const float u = -1.0f + 2.0f * static_cast<float>(i) / static_cast<float>(kSteps);
            const float x = 0.5f * (leftX + rightX) + 0.5f * (rightX - leftX) * u;
            const float y = yAnchor + sag * (1.0f - (std::cosh(kShape * u) - 1.0f) / denom);
            if (i == 0)
                path.moveTo(mx(x), my(y));
            else
                path.lineTo(mx(x), my(y));
        }
        return path;
    };

    // Twin tension pillars, counter-arch, and standing nodal wave in stepped-back ink
    canvas.setColor(faded);
    canvas.segment(mx(leftX), my(topY), mx(leftX), my(botY), inner, true);
    canvas.segment(mx(rightX), my(topY), mx(rightX), my(botY), inner, true);
    const auto upperArc = buildCatenary(botY - 12.0f, -118.0f);
    canvas.stroke(upperArc, 0.0f, 0.0f, clipW, clipH, inner, visage::Path::Join::Round, visage::Path::EndCap::Round);

    visage::Path wave;
    constexpr int kWaveSteps = 20;
    for (int i = 0; i <= kWaveSteps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kWaveSteps);
        const float x = leftX + (rightX - leftX) * t;
        const float y = (c + 6.0f) - 62.0f * std::sin(3.14159265f * t) * std::cos(3.14159265f * t) * 1.45f;
        if (i == 0)
            wave.moveTo(mx(x), my(y));
        else
            wave.lineTo(mx(x), my(y));
    }
    canvas.stroke(wave, 0.0f, 0.0f, clipW, clipH, inner, visage::Path::Join::Round, visage::Path::EndCap::Round);

    // Primary suspended catenary curve + suspension anchor nodes + vertex node
    const auto mainArc = buildCatenary(topY + 8.0f, 152.0f);
    canvas.setColor(ink);
    canvas.stroke(mainArc, 0.0f, 0.0f, clipW, clipH, stroke, visage::Path::Join::Round, visage::Path::EndCap::Round);
    canvas.circle(mx(leftX) - dotR, my(topY + 8.0f) - dotR, 2.0f * dotR);
    canvas.circle(mx(rightX) - dotR, my(topY + 8.0f) - dotR, 2.0f * dotR);
    const float vR = dotR * 0.92f;
    canvas.circle(mx(c) - vR, my(topY + 8.0f + 152.0f) - vR, 2.0f * vR);
}

} // namespace ct::ui
