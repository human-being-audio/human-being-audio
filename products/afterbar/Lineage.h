// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Roll.h"

namespace afterbar {
inline const juce::String chevron = juce::String::fromUTF8(" \xe2\x80\xba ");
inline const juce::String ellipsis = juce::String::fromUTF8("\xe2\x80\xa6");

// What a take's cell says of where it came from. A take that stands alone says nothing.
inline juce::String origin(const Lane& lane, int slot) {
    if (lane.lands(slot))
        return "to B";
    const int from = lane.follows(slot);
    return from == standalone ? juce::String{} : "after " + stepName(from);
}

// A take cell's origin, set small in its bottom-right corner over a fade of the notes beneath it.
inline void paintOrigin(juce::Graphics& g, juce::Rectangle<int> cell, const juce::String& tag, juce::Colour fill,
                        juce::Colour colour) {
    if (tag.isEmpty())
        return;
    const auto type = font(11);
    const int w = juce::GlyphArrangement::getStringWidthInt(type, tag);
    const juce::Rectangle<int> box{cell.getRight() - 9 - w, cell.getBottom() - 16, w, 13};
    const auto fade = float(box.getX() - 16), edge = float(box.getX() - 4);
    g.setGradientFill(juce::ColourGradient(fill.withAlpha(0.f), fade, 0, fill, edge, 0, false));
    g.fillRect(juce::Rectangle<float>(fade, float(box.getY()), float(box.getRight() + 1) - fade,
                                      float(cell.getBottom() - 4 - box.getY())));
    g.setFont(type);
    g.setColour(colour);
    g.drawText(tag, box, juce::Justification::centredRight, false);
}

// The steps joined by chevrons. Until the line fits, the earliest after the first give way to an ellipsis; the
// first and the last two always show.
inline juce::String chainText(juce::StringArray steps, const juce::Font& font, float width) {
    auto text = steps.joinIntoString(chevron);
    while (steps.size() > 4 && juce::GlyphArrangement::getStringWidth(font, text) > width) {
        if (steps[1] == ellipsis)
            steps.remove(2);
        else
            steps.set(1, ellipsis);
        text = steps.joinIntoString(chevron);
    }
    return text;
}

// Items joined by dots. Until the line fits, the last give way to a count of how many more there are.
inline juce::String listText(const juce::StringArray& items, const juce::Font& font, float width) {
    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
    auto text = items.joinIntoString(dot);
    for (int shown = items.size() - 1; shown > 0 && juce::GlyphArrangement::getStringWidth(font, text) > width; --shown)
        text = items.joinIntoString(dot, 0, shown) + dot + juce::String(items.size() - shown) + " more";
    return text;
}
} // namespace afterbar
