// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

namespace sk::ui {

// Mirrors products/skewline/brand/build.py: spectral shear lines above a flat zero-shift sub rail.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded, float clipW,
                     float clipH) {
    const float k = 20.0f * scale / 334.0f;
    const auto stroke = [&](auto&& build, float w, unsigned colour) {
        visage::Path path;
        build(path);
        canvas.setColor(colour);
        canvas.stroke(path, 0, 0, clipW, clipH, w * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    stroke(
        [&](visage::Path& p) {
            p.moveTo(ox + 19 * k, oy + 295 * k);
            p.lineTo(ox + 315 * k, oy + 295 * k);
        },
        34, ink);
    stroke(
        [&](visage::Path& p) {
            p.moveTo(ox + 35 * k, oy + 215 * k);
            p.lineTo(ox + 155 * k, oy + 215 * k);
            p.lineTo(ox + 255 * k, oy + 41 * k);
            p.lineTo(ox + 305 * k, oy + 41 * k);
        },
        32, ink);
    stroke(
        [&](visage::Path& p) {
            p.moveTo(ox + 35 * k, oy + 128 * k);
            p.lineTo(ox + 108 * k, oy + 128 * k);
            p.lineTo(ox + 182 * k, oy + 41 * k);
        },
        26, faded);
    stroke(
        [&](visage::Path& p) {
            p.moveTo(ox + 195 * k, oy + 215 * k);
            p.lineTo(ox + 299 * k, oy + 128 * k);
        },
        26, faded);
}

} // namespace sk::ui
