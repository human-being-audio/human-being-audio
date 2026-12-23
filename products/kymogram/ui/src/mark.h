// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <array>

namespace vn::ui {

// Kymogram's mark, drawn constant for constant with brand/build.py inside a 334-unit square rendered 20 * scale
// pixels across, centred at (cx, cy): the main scale's ticks above the rail, the slider's below, and the reading.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto mx = [&](float u) { return ox + u * k; };
    const auto my = [&](float v) { return oy + v * k; };

    constexpr float kStroke = 26.0f, kInner = 20.0f, kHalf = 13.0f, kC = 167.0f, kEdge = 334.0f - kHalf;
    constexpr float kMainTop = 58.0f, kSliderBottom = 334.0f - kMainTop;
    constexpr std::array<float, 4> kMainTicks{47.0f, 107.0f, 227.0f, 287.0f};
    constexpr std::array<float, 4> kSliderTicks{59.0f, 113.0f, 221.0f, 275.0f};

    canvas.setColor(faded);
    for (float x : kMainTicks)
        canvas.segment(mx(x), my(kMainTop), mx(x), my(kC), kInner * k, true);
    for (float x : kSliderTicks)
        canvas.segment(mx(x), my(kC), mx(x), my(kSliderBottom), kInner * k, true);
    canvas.setColor(ink);
    canvas.segment(mx(kHalf), my(kC), mx(kEdge), my(kC), kStroke * k, true);
    canvas.segment(mx(kC), my(kHalf), mx(kC), my(kEdge), kStroke * k, true);
}

} // namespace vn::ui
