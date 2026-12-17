// SPDX-License-Identifier: GPL-3.0-or-later
// The kit's type voices: plain text in ink, tabular numbers that never shiver, and small tracked
// capitals for labels. Coordinates are pixels of the current frame; sizes are design pixels.
#pragma once

#include "context.h"

#include <string>
#include <string_view>

namespace hba::kit {

// Draw in the theme's ink (the default for every text call).
inline constexpr unsigned kInk = 0u;

inline visage::Font font(const Context& context, float designSize, Weight weight = Weight::regular) {
    return hba::ui::fontPx(context.textPx(designSize), context.displayScale(), weight);
}

void text(visage::Canvas& canvas, const Context& context, const std::string& s, float x, float y, float w, float h,
          float designSize, float alpha = 1.0f, Weight weight = Weight::regular,
          visage::Font::Justification just = visage::Font::kLeft, unsigned argb = kInk);
float textWidth(const Context& context, std::string_view s, float designSize, Weight weight = Weight::regular);

// Digits all take the width of a zero, so a changing number does not shiver. Returns the width.
float tabular(visage::Canvas& canvas, const Context& context, std::string_view s, float x, float y, float h,
              float designSize, float alpha = 1.0f, Weight weight = Weight::regular,
              visage::Font::Justification just = visage::Font::kLeft, float w = 0.0f, unsigned argb = kInk);

// What the small capitals draw: every letter raised except a unit's, which keep the case they are written in
// ("0.68 ms AT 48.0 kHz", "PEAK, dBFS"): "MS" and "DBFS" read as other words.
std::string capsText(std::string_view s);

// `s` as it fits `width` in plain text: whole if it fits, else its start and its last word with an ellipsis between
// ("Imprint Gla… A"), so names that differ only at the end stay apart.
std::string fitText(const Context& context, std::string_view s, float width, float designSize,
                    Weight weight = Weight::regular);

// Small tracked capitals: the label voice (capsText). Returns the drawn width.
float caps(visage::Canvas& canvas, const Context& context, std::string_view s, float x, float y, float h,
           float alpha = 0.5f, float designSize = 9.5f, visage::Font::Justification just = visage::Font::kLeft,
           float w = 0.0f, unsigned argb = kInk);
float capsWidth(const Context& context, std::string_view s, float designSize = 9.5f);
// `s` as it fits `width` in small capitals, shortened as fitText shortens plain text.
std::string fitCaps(const Context& context, std::string_view s, float width, float designSize = 9.5f);

// "G#7" for a frequency (nearest equal-tempered note).
std::string noteName(float hz);

inline void hline(visage::Canvas& canvas, float x, float y, float w, float thickness, unsigned argb) {
    canvas.setColor(argb);
    canvas.rectangle(x, y - thickness * 0.5f, w, thickness);
}

inline void vline(visage::Canvas& canvas, float x, float y, float h, float thickness, unsigned argb) {
    canvas.setColor(argb);
    canvas.rectangle(x - thickness * 0.5f, y, thickness, h);
}

} // namespace hba::kit
