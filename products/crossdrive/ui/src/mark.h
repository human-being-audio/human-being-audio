// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

#include <cmath>
#include <numbers>

namespace xd::ui {

inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const auto k = 20.0f * scale / 334.0f;
    auto bar = [&](float d, unsigned color) {
        visage::Path path;
        path.moveTo(cx - 148 * k, cy - d);
        path.lineTo(cx - 84 * k, cy - d);
        path.lineTo(cx + 84 * k, cy + d);
        path.lineTo(cx + 148 * k, cy + d);
        canvas.setColor(color);
        canvas.stroke(path, 0, 0, clipW, clipH, 38 * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };
    bar(148 * k, ink);
    bar(-148 * k, faded);
    bar(0, ink);
}

} // namespace xd::ui
