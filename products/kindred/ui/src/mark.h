// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <visage/graphics.h>

namespace kd::ui {

// Kindred's mark, drawn as brand/build.py draws it, constant for constant: the pinned sound, a dot in its ring, in
// `ink`, and two of its kin stepped back in `faded`, the nearer one larger. Centred at (cx, cy); the mark's 334-unit
// square is 20 * scale pixels across.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, unsigned faded) {
    constexpr float kMark = 334.0f, kRing = 30.0f, kPin = 112.0f, kCore = 46.0f, kNear = 56.0f, kFar = 34.0f;
    const float k = 20.0f * scale / kMark;
    const float x0 = cx - kMark * 0.5f * k, y0 = cy - kMark * 0.5f * k;
    const auto at = [&](float x, float y) { return visage::Point{x0 + x * k, y0 + y * k}; };
    const visage::Point pin = at(kPin + kRing * 0.5f, kMark - kPin - kRing * 0.5f);
    const visage::Point near = at(kMark - kNear, kNear), far = at(kMark - kFar, kMark - kFar);
    canvas.setColor(faded);
    canvas.circle(near.x - kNear * k, near.y - kNear * k, 2.0f * kNear * k);
    canvas.circle(far.x - kFar * k, far.y - kFar * k, 2.0f * kFar * k);
    canvas.setColor(ink);
    const float outer = (kPin + kRing * 0.5f) * k;
    canvas.ring(pin.x - outer, pin.y - outer, 2.0f * outer, kRing * k);
    canvas.circle(pin.x - kCore * k, pin.y - kCore * k, 2.0f * kCore * k);
}

} // namespace kd::ui
