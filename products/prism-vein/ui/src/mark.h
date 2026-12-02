#pragma once

#include <hba/ui/theme.h>
#include <visage/graphics.h>

#include <cmath>
#include <numbers>

namespace pv::ui {

// The mark (brand/build.py, brand/logo/prism-vein-mark-on-dark.svg): the prism at work. One beam enters the left
// face of a prism (a step back), a dot where it meets the glass, and leaves the right face as three veins of light
// fanning apart. Draws it centred on (cx, cy), 20 * scale pixels across, in `ink` (the prism at the stepped-back
// alpha 0.55, as brand.py's SECOND); `width`/`height` are the canvas region for the path strokes.
inline void drawMark(visage::Canvas& canvas, float cx, float cy, float scale, unsigned ink, float width, float height) {
    // brand/build.py's geometry, in the mark's 334-unit square.
    constexpr float kMark = 334.0f, kStroke = 30.0f;
    constexpr float kBase = 150.0f, kHeight = 176.0f, kApex = 140.0f;
    constexpr float kDot = 27.0f, kClear = 34.0f, kAlong = 50.0f, kFanDegrees = 17.0f;
    constexpr float kMiddle = 0.5f * kMark;
    const float k = 20.0f * scale / kMark;
    const auto px = [cx, k](float mx) { return cx + (mx - kMiddle) * k; };
    const auto py = [cy, k](float my) { return cy + (my - kMiddle) * k; };
    const float stroke = kStroke * k;

    visage::Path prism;
    prism.moveTo(px(kApex), py(kMiddle - 0.5f * kHeight));
    prism.lineTo(px(kApex - 0.5f * kBase), py(kMiddle + 0.5f * kHeight));
    prism.lineTo(px(kApex + 0.5f * kBase), py(kMiddle + 0.5f * kHeight));
    prism.close();
    canvas.setColor(hba::ui::colour::withAlpha(ink, 0.55f));
    canvas.stroke(prism, 0.0f, 0.0f, width, height, stroke, visage::Path::Join::Round, visage::Path::EndCap::Round);

    const float face = std::hypot(0.5f * kBase, kHeight);
    const float downX = 0.5f * kBase / face, downY = kHeight / face;   // along the right face, away from the apex
    const float entry = kApex - 0.25f * kBase;                         // the left face's middle
    const float out = kApex + 0.25f * kBase + kClear * face / kHeight; // just clear of the right face's middle
    const float end = kMark - 0.5f * kStroke;
    visage::Path light;
    light.moveTo(px(0.5f * kStroke), py(kMiddle));
    light.lineTo(px(entry), py(kMiddle));
    for (int vein = -1; vein <= 1; ++vein) {
        const float side = static_cast<float>(vein);
        const float startX = out + side * kAlong * downX, startY = kMiddle + side * kAlong * downY;
        const float slope = std::tan(side * kFanDegrees * std::numbers::pi_v<float> / 180.0f);
        light.moveTo(px(startX), py(startY));
        light.lineTo(px(end), py(startY + (end - startX) * slope));
    }
    canvas.setColor(ink);
    canvas.stroke(light, 0.0f, 0.0f, width, height, stroke, visage::Path::Join::Round, visage::Path::EndCap::Round);
    const float dot = kDot * k;
    canvas.circle(px(entry) - dot, py(kMiddle) - dot, 2.0f * dot);
}

} // namespace pv::ui
