// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Continuum's mark in code, constant for constant with brand/build.py: two poles joined by a geodesic, its mirror
// behind it, and the ring at the midpoint where a partial is half way to its target.
#pragma once

#include <visage/graphics.h>

namespace cn::ui {

struct MarkInks {
    unsigned ink = 0;    // the geodesic and the ring
    unsigned ghost = 0;  // the mirrored arc
    unsigned pole = 0;   // where a partial starts
    unsigned accent = 0; // where it arrives
    unsigned bg = 0;     // behind the ring
};

// Draws the mark `size` design pixels across, centred on (cx, cy) in a view `viewW` x `viewH`.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float size, const MarkInks& inks, float viewW,
                     float viewH) {
    const float k = size / 334.0f;
    const float ox = cx - 167.0f * k;
    const float oy = cy - 167.0f * k;
    const auto cubicAt = [](float p0, float p1, float p2, float p3, float t) {
        const float u = 1.0f - t;
        return u * u * u * p0 + 3.0f * u * u * t * p1 + 3.0f * u * t * t * p2 + t * t * t * p3;
    };
    const auto arc = [&](float x0, float y0, float c1x, float c1y, float c2x, float c2y, float x3, float y3,
                         float stroke, unsigned colour) {
        visage::Path p;
        p.moveTo(ox + x0 * k, oy + y0 * k);
        constexpr int kSteps = 24;
        for (int i = 1; i <= kSteps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kSteps);
            p.lineTo(ox + cubicAt(x0, c1x, c2x, x3, t) * k, oy + cubicAt(y0, c1y, c2y, y3, t) * k);
        }
        canvas.setColor(colour);
        canvas.stroke(p, 0.0f, 0.0f, viewW, viewH, stroke * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
    };
    arc(42.0f, 106.0f, 120.0f, 106.0f, 214.0f, 228.0f, 292.0f, 228.0f, 24.0f, inks.ghost);
    arc(42.0f, 246.0f, 122.0f, 246.0f, 212.0f, 88.0f, 292.0f, 88.0f, 30.0f, inks.ink);
    const float pole = 26.0f * k;
    canvas.setColor(inks.pole);
    canvas.circle(ox + 42.0f * k - pole, oy + 246.0f * k - pole, 2.0f * pole);
    canvas.setColor(inks.accent);
    canvas.circle(ox + 292.0f * k - pole, oy + 88.0f * k - pole, 2.0f * pole);
    const float bead = 34.0f * k;
    canvas.setColor(inks.bg);
    canvas.circle(ox + 167.0f * k - bead, oy + 167.0f * k - bead, 2.0f * bead);
    canvas.setColor(inks.ink);
    canvas.ring(ox + 167.0f * k - bead, oy + 167.0f * k - bead, 2.0f * bead, 22.0f * k);
}

} // namespace cn::ui
