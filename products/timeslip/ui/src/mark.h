// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

namespace tl::ui {

// Mirrors products/timeslip/brand/build.py: real-time diagonal crossed by a curved time-slip trajectory and head dot.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const auto stroke = [&](auto&& build, float w, unsigned colour) {
        visage::Path path;
        build(path);
        canvas.setColor(colour);
        canvas.stroke(path, 0, 0, clipW, clipH, w * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    stroke(
        [&](visage::Path& p) {
            p.moveTo(ox + 32 * k, oy + 58 * k);
            p.lineTo(ox + 288 * k, oy + 274 * k);
        },
        22, faded);
    const auto addCubic = [](visage::Path& p, float x0, float y0, float x1, float y1, float x2, float y2, float x3,
                             float y3) {
        constexpr int kSteps = 16;
        for (int i = 1; i <= kSteps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kSteps);
            const float u = 1.0f - t;
            const float bx = u * u * u * x0 + 3.0f * u * u * t * x1 + 3.0f * u * t * t * x2 + t * t * t * x3;
            const float by = u * u * u * y0 + 3.0f * u * u * t * y1 + 3.0f * u * t * t * y2 + t * t * t * y3;
            p.lineTo(bx, by);
        }
    };
    stroke(
        [&](visage::Path& p) {
            p.moveTo(ox + 32 * k, oy + 58 * k);
            addCubic(p, ox + 32 * k, oy + 58 * k, ox + 122 * k, oy + 58 * k, ox + 148 * k, oy + 176 * k, ox + 202 * k,
                     oy + 226 * k);
            p.lineTo(ox + 202 * k, oy + 118 * k);
            addCubic(p, ox + 202 * k, oy + 118 * k, ox + 236 * k, oy + 118 * k, ox + 260 * k, oy + 148 * k,
                     ox + 288 * k, oy + 166 * k);
        },
        30, ink);
    canvas.setColor(ink);
    canvas.circle(ox + (202 - 28) * k, oy + (118 - 28) * k, 56 * k);
}

} // namespace tl::ui
