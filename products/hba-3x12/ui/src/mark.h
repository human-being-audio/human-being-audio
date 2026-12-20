// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

namespace hx::ui {

// HBA-3X12’s three folds, drawn constant-for-constant with brand/build.py inside a 334-unit square
// rendered 20 * scale pixels across, centred at (cx, cy).
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto mx = [&](float u) { return ox + u * k; };
    const auto my = [&](float v) { return oy + v * k; };

    for (const float y : {0.0f, 68.0f, 136.0f}) {
        visage::Path path;
        path.moveTo(mx(16.0f), my(182.0f + y));
        path.bezierTo(mx(92.0f), my(182.0f + y), mx(92.0f), my(16.0f + y), mx(167.0f), my(16.0f + y));
        path.bezierTo(mx(242.0f), my(16.0f + y), mx(242.0f), my(182.0f + y), mx(318.0f), my(182.0f + y));
        canvas.setColor(y == 68.0f ? faded : ink);
        canvas.stroke(path, 0.0f, 0.0f, clipW, clipH, 32.0f * k, visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
    }
}

} // namespace hx::ui
