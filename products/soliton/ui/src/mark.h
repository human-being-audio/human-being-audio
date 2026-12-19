// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

namespace so::ui {

inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto mx = [&](float u) { return ox + u * k; };
    const auto my = [&](float v) { return oy + v * k; };

    auto crest = [&](float edge, float apex, float shoulder, unsigned color) {
        visage::Path path;
        path.moveTo(mx(16), my(edge));
        path.bezierTo(mx(124), my(edge), mx(shoulder), my(apex), mx(167), my(apex));
        path.bezierTo(mx(334 - shoulder), my(apex), mx(210), my(edge), mx(318), my(edge));
        canvas.setColor(color);
        canvas.stroke(path, 0, 0, clipW, clipH, 32 * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };
    crest(195, 16, 80, ink);
    crest(257, 318, 108, faded);
    canvas.setColor(ink);
    canvas.circle(mx(136), my(145), 62 * k);
}
} // namespace so::ui
