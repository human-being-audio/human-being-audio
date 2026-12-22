// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hitglide's mark in code — matches brand/build.py constant for constant:
// three accelerating vertical impact pillars compressing exponentially rightward under a sweeping
// parabolic fusion arc locked onto the vertical Beat-1 boundary bar.
#pragma once

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace rc::ui {

inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned primary, unsigned secondary,
                     float /*viewW*/ = 0.0f, float /*viewH*/ = 0.0f) {
    // Matches brand/build.py: MARK = 334, STROKE = 26, PILLARS = ((48,206),(118,174),(168,134)), BASE_Y = 278,
    // BEAT1_X = 286, BEAT1_TOP = 64, ARC = M48,218 Q182,196 286,74.
    const float unit = 22.0f * scale / 334.0f;
    const float ox = cx - 167.0f * unit;
    const float oy = cy - 167.0f * unit;
    const float stroke = std::max(1.0f, 26.0f * unit);
    const float pStroke = std::max(0.9f, 26.0f * 0.88f * unit);
    const float baseY = oy + 278.0f * unit;

    // Three compressing vertical impact pillars
    constexpr std::array<std::pair<float, float>, 3> kPillars{{{48.0f, 206.0f}, {118.0f, 174.0f}, {168.0f, 134.0f}}};
    for (std::size_t i = 0; i < kPillars.size(); ++i) {
        const float px = ox + kPillars[i].first * unit;
        const float py = oy + kPillars[i].second * unit;
        canvas.setColor(i < 2 ? secondary : primary);
        canvas.segment(px, baseY, px, py, pStroke, true);
    }

    // Quadratic Bezier fusion arc: (48,218) -> ctrl(182,196) -> (286,74)
    canvas.setColor(primary);
    constexpr int kSteps = 12;
    float prevX = ox + 48.0f * unit;
    float prevY = oy + 218.0f * unit;
    for (int i = 1; i <= kSteps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSteps);
        const float mt = 1.0f - t;
        const float x = ox + (mt * mt * 48.0f + 2.0f * mt * t * 182.0f + t * t * 286.0f) * unit;
        const float y = oy + (mt * mt * 218.0f + 2.0f * mt * t * 196.0f + t * t * 74.0f) * unit;
        canvas.segment(prevX, prevY, x, y, stroke, true);
        prevX = x;
        prevY = y;
    }

    // Locked Beat-1 boundary bar
    const float bx = ox + 286.0f * unit;
    canvas.segment(bx, baseY, bx, oy + 64.0f * unit, stroke, true);
}

} // namespace rc::ui
