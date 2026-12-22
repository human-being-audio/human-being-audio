// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

namespace cr::ui {

// Peak Mantle's mark, drawn constant for constant with brand/build.py:
//   - shaved_cap: M106,82 C132,36 202,36 228,82 (stroke 28 * 0.86, faded ink)
//   - horizon   : M26,132 L308,132 (stroke 28, full ink)
//   - crest     : M26,262 C88,262 108,186 167,186 C226,186 246,262 308,262 (stroke 28, full ink)
// Centred at (cx, cy); the 334-unit square is 20 * scale pixels across.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float stroke = 28.0f * k;
    const auto mapX = [&](float x) { return cx + (x - 167.0f) * k; };
    const auto mapY = [&](float y) { return cy + (y - 167.0f) * k; };

    const auto cubicTo = [&](visage::Path& path, float x0, float y0, float x1, float y1, float x2, float y2, float x3,
                             float y3) {
        constexpr int kSteps = 24;
        for (int i = 1; i <= kSteps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kSteps);
            const float u = 1.0f - t;
            const float bx = u * u * u * x0 + 3.0f * u * u * t * x1 + 3.0f * u * t * t * x2 + t * t * t * x3;
            const float by = u * u * u * y0 + 3.0f * u * u * t * y1 + 3.0f * u * t * t * y2 + t * t * t * y3;
            path.lineTo(mapX(bx), mapY(by));
        }
    };

    // Shaved peak cap above the ceiling horizon in faded ink
    {
        visage::Path cap;
        cap.moveTo(mapX(106.0f), mapY(82.0f));
        cubicTo(cap, 106.0f, 82.0f, 132.0f, 36.0f, 202.0f, 36.0f, 228.0f, 82.0f);
        canvas.setColor(faded);
        canvas.stroke(cap, 0.0f, 0.0f, clipW, clipH, stroke * 0.86f, visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
    }

    // Crisp horizontal mastering ceiling horizon in full ink
    canvas.setColor(ink);
    canvas.segment(mapX(26.0f), mapY(132.0f), mapX(308.0f), mapY(132.0f), stroke, true);

    // Broad dispersed crest ridge flowing cleanly beneath the horizon in full ink
    {
        visage::Path crest;
        crest.moveTo(mapX(26.0f), mapY(262.0f));
        cubicTo(crest, 26.0f, 262.0f, 88.0f, 262.0f, 108.0f, 186.0f, 167.0f, 186.0f);
        cubicTo(crest, 167.0f, 186.0f, 226.0f, 186.0f, 246.0f, 262.0f, 308.0f, 262.0f);
        canvas.setColor(ink);
        canvas.stroke(crest, 0.0f, 0.0f, clipW, clipH, stroke, visage::Path::Join::Round, visage::Path::EndCap::Round);
    }
}

} // namespace cr::ui
