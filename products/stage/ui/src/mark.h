// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

namespace st::ui {

// A stage's frame with one figure on it, as brand/build.py draws it.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const auto x = [&](float at) { return cx + (at - 167.0f) * k; };
    const auto y = [&](float at) { return cy + (at - 167.0f) * k; };
    const auto stroke = [&](const visage::Path& path, unsigned colour) {
        canvas.setColor(colour);
        canvas.stroke(path, 0, 0, clipW, clipH, 38.0f * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };
    visage::Path figure;
    figure.moveTo(x(167.0f), y(315.0f));
    figure.lineTo(x(167.0f), y(159.0f));
    stroke(figure, faded);
    visage::Path frame;
    frame.moveTo(x(35.0f), y(315.0f));
    frame.lineTo(x(35.0f), y(35.0f));
    frame.lineTo(x(299.0f), y(35.0f));
    frame.lineTo(x(299.0f), y(315.0f));
    stroke(frame, ink);
}

} // namespace st::ui
