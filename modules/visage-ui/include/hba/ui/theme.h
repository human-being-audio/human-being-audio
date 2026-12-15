// SPDX-License-Identifier: GPL-3.0-or-later
// Shared Human Being Audio Visage colour tokens, the Inter fonts by weight, and the Live tick interface.
#pragma once

#include <embedded/hba_fonts.h>
#include <visage/graphics.h>

#include <algorithm>
#include <cmath>

namespace hba::ui {

struct Live {
    virtual ~Live() = default;
    virtual void tick() = 0;
};

namespace colour {
inline constexpr unsigned window = 0xff0a0d12;
inline constexpr unsigned text = 0xffe6ebf0;
inline constexpr unsigned textFaint = 0xff566170;

constexpr unsigned withAlpha(unsigned argb, float alpha) {
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    return (argb & 0x00ffffffu) | (static_cast<unsigned>(a * 255.0f + 0.5f) << 24);
}

// Per-channel (alpha included) blend from `a` at t = 0 to `b` at t = 1; t is clamped, NaN reads as 0.
inline unsigned lerpArgb(unsigned a, unsigned b, float t) {
    const float u = std::isfinite(t) ? std::clamp(t, 0.0f, 1.0f) : 0.0f;
    const auto mix = [a, b, u](unsigned shift) {
        const auto ca = static_cast<float>((a >> shift) & 0xffu);
        const auto cb = static_cast<float>((b >> shift) & 0xffu);
        return static_cast<unsigned>(std::lround(ca + (cb - ca) * u)) << shift;
    };
    return mix(24) | mix(16) | mix(8) | mix(0);
}

// Scales the RGB channels by `gain` (clamped to 0..255 per channel), keeping alpha.
inline unsigned scaleRgb(unsigned argb, float gain) {
    const float g = std::isfinite(gain) ? std::max(0.0f, gain) : 0.0f;
    const auto scale = [argb, g](unsigned shift) {
        const auto c = static_cast<float>((argb >> shift) & 0xffu);
        return static_cast<unsigned>(std::lround(std::min(255.0f, c * g))) << shift;
    };
    return (argb & 0xff000000u) | scale(16) | scale(8) | scale(0);
}
} // namespace colour

enum class Weight { regular, medium, semibold };

// A font for a display of `displayScale` (2 on a Retina screen). Visage draws a font at round(size x the display's
// scale) and advances its glyphs by whole pixels at that size, so a width is only the width drawn when it is measured
// at that scale: taken at 1x it is as much as a tenth off what a 1.25x, 1.5x or 2x display draws. A font is never made
// without one.
inline visage::Font fontPx(float pixelSize, float displayScale, Weight weight = Weight::regular) {
    const auto& file = weight == Weight::semibold ? fonts::Inter_SemiBold_ttf
                       : weight == Weight::medium ? fonts::Inter_Medium_ttf
                                                  : fonts::Inter_Regular_ttf;
    return visage::Font(pixelSize, file, displayScale);
}

} // namespace hba::ui
