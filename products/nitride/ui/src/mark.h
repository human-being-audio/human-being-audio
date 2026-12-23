// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

namespace hl::ui {

// Nitride's octahedral crystal mark, drawn constant-for-constant with brand/build.py inside a 334-unit square
// rendered 20 * scale pixels across, centred at (cx, cy).
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto mx = [&](float u) { return ox + u * k; };
    const auto my = [&](float v) { return oy + v * k; };

    const float stroke = 26.0f * k;
    const float inner = 20.0f * k;
    const float half = 13.0f;
    const float c = 167.0f;
    const float edge = 334.0f - half;
    const float leftNode = 114.0f;
    const float rightNode = 220.0f;
    const float dotR = 18.0f * k;

    // Stepped-back equatorial horizon and right crystal cleavage ridge.
    canvas.setColor(faded);
    canvas.segment(mx(half), my(c), mx(edge), my(c), inner, true);
    canvas.segment(mx(c), my(half), mx(rightNode), my(c), inner, true);
    canvas.segment(mx(rightNode), my(c), mx(c), my(edge), inner, true);

    // Outer octahedral diamond silhouette + left cleavage ridge + dual focal nodes.
    visage::Path outer;
    outer.moveTo(mx(c), my(half));
    outer.lineTo(mx(edge), my(c));
    outer.lineTo(mx(c), my(edge));
    outer.lineTo(mx(half), my(c));
    outer.close();
    canvas.setColor(ink);
    canvas.stroke(outer, 0.0f, 0.0f, clipW, clipH, stroke, visage::Path::Join::Round, visage::Path::EndCap::Round);
    canvas.segment(mx(c), my(half), mx(leftNode), my(c), inner, true);
    canvas.segment(mx(leftNode), my(c), mx(c), my(edge), inner, true);
    canvas.circle(mx(leftNode) - dotR, my(c) - dotR, 2.0f * dotR);
    canvas.circle(mx(rightNode) - dotR, my(c) - dotR, 2.0f * dotR);
}

} // namespace hl::ui
