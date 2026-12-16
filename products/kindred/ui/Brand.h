// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

// Kindred's mark and logotype, drawn constant for constant as brand/build.py and design/studio/brand.py draw them:
// the pinned sound, a dot in its ring, and two of its kin stepped back, in a 334-unit square.
namespace kd::ui::brand {
inline constexpr float square = 334, ringWidth = 30, pinRadius = 112, core = 46, nearRadius = 56, farRadius = 34;
inline constexpr float pinX = pinRadius + ringWidth / 2, pinY = square - pinRadius - ringWidth / 2;
inline constexpr float nearX = square - nearRadius, nearY = nearRadius;
inline constexpr float farX = square - farRadius, farY = square - farRadius;
inline constexpr float steppedBack = .55f;
// The top bar's proportions: the mark 20 px, the name 15.5 px, 8 px between them.
inline constexpr float nameSize = 15.5f / 20, nameGap = 8.f / 20;
inline constexpr const char* name = "kindred";

inline void drawMark(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour c) {
    const float s = std::min(area.getWidth(), area.getHeight()) / square;
    const auto at = [&](float x, float y) { return juce::Point<float>{area.getX() + x * s, area.getY() + y * s}; };
    const auto dot = [&](float x, float y, float r) {
        const auto p = at(x, y);
        g.fillEllipse(p.x - r * s, p.y - r * s, 2 * r * s, 2 * r * s);
    };
    g.setColour(c);
    const auto pin = at(pinX, pinY);
    g.drawEllipse(pin.x - pinRadius * s, pin.y - pinRadius * s, 2 * pinRadius * s, 2 * pinRadius * s, ringWidth * s);
    dot(pinX, pinY, core);
    g.setColour(c.withMultipliedAlpha(steppedBack));
    dot(nearX, nearY, nearRadius);
    dot(farX, farY, farRadius);
}

// The mark `markSize` across at `origin` (its top left) and the name beside it, its line box centred on the mark.
// Returns the logotype's width.
inline float drawLogotype(juce::Graphics& g, juce::Point<float> origin, float markSize, juce::Colour c,
                          const std::function<juce::Font(float)>& medium) {
    drawMark(g, {origin.x, origin.y, markSize, markSize}, c);
    const auto f = medium(markSize * nameSize);
    const float x = origin.x + markSize * (1 + nameGap);
    const float baseline = origin.y + markSize * .5f + (f.getAscent() - f.getDescent()) * .5f;
    g.setColour(c);
    g.setFont(f);
    g.drawSingleLineText(name, juce::roundToInt(x), juce::roundToInt(baseline));
    return markSize * (1 + nameGap) + juce::GlyphArrangement::getStringWidth(f, name);
}
} // namespace kd::ui::brand
