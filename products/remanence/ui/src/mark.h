// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Remanence's mark in code — matches brand/build.py constant for constant:
// twin counter-balanced tape reels (left in full ink, right stepped back in faded ink) bridged by a
// taut lower oxide ribbon across the record/play head path.
#pragma once

#include <visage/graphics.h>

#include <algorithm>
#include <cmath>

namespace rm::ui {

inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned primary, unsigned secondary,
                     float /*viewW*/ = 0.0f, float /*viewH*/ = 0.0f) {
    // brand.py uses MARK = 334, STROKE = 26, REEL_R = 76, HUB_R = 22, OFFSET_X = 76, REEL_Y = 128, TAPE_Y = 264.
    const float unit = 22.0f * scale / 334.0f;
    const float ox = cx - 167.0f * unit;
    const float oy = cy - 167.0f * unit;
    const float stroke = std::max(1.0f, 26.0f * unit);
    const float hubStroke = std::max(0.8f, 26.0f * 0.72f * unit);
    const float lx = ox + (167.0f - 76.0f) * unit;
    const float rx = ox + (167.0f + 76.0f) * unit;
    const float ry = oy + 128.0f * unit;
    const float ty = oy + 264.0f * unit;
    const float reelR = 76.0f * unit;
    const float hubR = 22.0f * unit;

    const auto drawRing = [&](float x, float y, float r, float w, unsigned col) {
        canvas.setColor(col);
        canvas.ring(x - r, y - r, r * 2.0f, w);
    };

    drawRing(lx, ry, reelR, stroke, primary);
    drawRing(lx, ry, hubR, hubStroke, primary);
    drawRing(rx, ry, reelR, stroke, secondary);
    drawRing(rx, ry, hubR, hubStroke, secondary);

    canvas.setColor(primary);
    canvas.segment(lx - 26.0f * unit, ty, rx + 26.0f * unit, ty, std::max(1.0f, stroke * 0.90f), true);
}

} // namespace rm::ui
