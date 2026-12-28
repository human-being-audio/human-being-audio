// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>

namespace wk::ui {

// Mirrors products/wakefield/brand/build.py: Mach V-cone wake behind an exciter dot over concentric wavefront arcs.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto stroke = [&](auto&& build, float w, unsigned colour) {
        visage::Path path;
        build(path);
        canvas.setColor(colour);
        canvas.stroke(path, 0, 0, clipW, clipH, w * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };
    const auto arc = [&](float acx, float acy, float r, float a0, float a1, float w, unsigned colour) {
        stroke(
            [&](visage::Path& p) {
                constexpr int steps = 14;
                for (int i = 0; i <= steps; ++i) {
                    const float a = a0 + (a1 - a0) * (static_cast<float>(i) / static_cast<float>(steps));
                    const float px = ox + (acx + r * std::cos(a)) * k;
                    const float py = oy + (acy + r * std::sin(a)) * k;
                    if (i == 0)
                        p.moveTo(px, py);
                    else
                        p.lineTo(px, py);
                }
            },
            w, colour);
    };

    stroke(
        [&](visage::Path& p) {
            p.moveTo(ox + 28.0f * k, oy + 62.0f * k);
            p.lineTo(ox + 274.0f * k, oy + 167.0f * k);
            p.lineTo(ox + 28.0f * k, oy + 272.0f * k);
        },
        30.0f, ink);
    arc(53.43f, 167.0f, 86.0f, -0.7559f, 0.7559f, 26.0f, faded);
    arc(-63.16f, 167.0f, 148.0f, -0.6119f, 0.6119f, 24.0f, faded);

    const float dr = 26.0f * k;
    canvas.setColor(ink);
    canvas.circle(ox + 286.0f * k - dr, oy + 167.0f * k - dr, dr * 2.0f);
}

} // namespace wk::ui
