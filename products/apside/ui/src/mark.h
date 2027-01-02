// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>

namespace aps::ui {

// Apside's orbital limit-cycle + curved Jawari bridge mark, drawn constant-for-constant with brand/build.py
// inside a 334-unit square rendered 20 * scale pixels across, centred at (cx, cy).
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto mx = [&](float u) { return ox + u * k; };
    const auto my = [&](float v) { return oy + v * k; };

    auto ellipsePath = [&](float ecx, float ecy, float rx, float ry) {
        visage::Path p;
        constexpr int kSteps = 32;
        for (int i = 0; i <= kSteps; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(kSteps);
            const float px = mx(ecx + rx * std::cos(a));
            const float py = my(ecy + ry * std::sin(a));
            if (i == 0)
                p.moveTo(px, py);
            else
                p.lineTo(px, py);
        }
        p.close();
        return p;
    };

    // Inner period-2 bifurcated shadow loop (faded)
    canvas.setColor(faded);
    canvas.stroke(ellipsePath(167.0f, 128.0f, 76.0f, 46.0f), 0.0f, 0.0f, clipW, clipH, 22.0f * k,
                  visage::Path::Join::Round, visage::Path::EndCap::Round);

    // Primary limit-cycle orbit ellipse
    canvas.setColor(ink);
    canvas.stroke(ellipsePath(167.0f, 134.0f, 122.0f, 84.0f), 0.0f, 0.0f, clipW, clipH, 28.0f * k,
                  visage::Path::Join::Round, visage::Path::EndCap::Round);

    // Curved Jawari bridge arch M34,274 Q167,196 300,274
    visage::Path arch;
    constexpr int kArchSteps = 16;
    for (int i = 0; i <= kArchSteps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kArchSteps);
        const float mt = 1.0f - t;
        const float ax = mt * mt * 34.0f + 2.0f * mt * t * 167.0f + t * t * 300.0f;
        const float ay = mt * mt * 274.0f + 2.0f * mt * t * 196.0f + t * t * 274.0f;
        if (i == 0)
            arch.moveTo(mx(ax), my(ay));
        else
            arch.lineTo(mx(ax), my(ay));
    }
    canvas.stroke(arch, 0.0f, 0.0f, clipW, clipH, 26.0f * k, visage::Path::Join::Round, visage::Path::EndCap::Round);

    // Periapsis contact dot at (167, 226), radius 24
    const float dotR = 24.0f * k;
    canvas.circle(mx(167.0f) - dotR, my(226.0f) - dotR, 2.0f * dotR);
}

} // namespace aps::ui
