// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

namespace ts::ui {

// Tessera's Voronoi mosaic mark, drawn constant-for-constant with brand/build.py inside a 334-unit square
// rendered 20 * scale pixels across, centred at (cx, cy).
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto mx = [&](float u) { return ox + u * k; };
    const auto my = [&](float v) { return oy + v * k; };

    const float stroke = 26.0f * k;
    const float inner = 22.0f * k;
    const float half = 13.0f;
    const float edge = 334.0f - half;
    const float jx = 152.0f;
    const float jy = 178.0f;
    const float dotR = 17.0f * k;

    // Stepped-back secondary facet ridge & node.
    canvas.setColor(faded);
    canvas.segment(mx(half), my(216.0f), mx(jx), my(jy), inner, true);
    canvas.circle(mx(226.0f) - dotR, my(88.0f) - dotR, 2.0f * dotR);

    // Outer frame + primary Voronoi triple-junction ridges + luminous seed nodes.
    visage::Path frame;
    frame.moveTo(mx(half), my(half));
    frame.lineTo(mx(edge), my(half));
    frame.lineTo(mx(edge), my(edge));
    frame.lineTo(mx(half), my(edge));
    frame.close();
    canvas.setColor(ink);
    canvas.stroke(frame, 0.0f, 0.0f, clipW, clipH, stroke, visage::Path::Join::Round, visage::Path::EndCap::Round);
    canvas.segment(mx(jx), my(jy), mx(112.0f), my(half), inner, true);
    canvas.segment(mx(jx), my(jy), mx(edge), my(124.0f), inner, true);
    canvas.segment(mx(jx), my(jy), mx(196.0f), my(edge), inner, true);
    canvas.circle(mx(82.0f) - dotR, my(118.0f) - dotR, 2.0f * dotR);
    canvas.circle(mx(246.0f) - dotR, my(238.0f) - dotR, 2.0f * dotR);
}

} // namespace ts::ui
