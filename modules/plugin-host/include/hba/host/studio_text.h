// SPDX-License-Identifier: GPL-3.0-or-later
// The editor's own type in what JUCE draws beside it: the desktop's menus (hba/host/juce_menu.h) and the dialogs
// (hba/host/studio_dialog.h).
#pragma once

#include <hba/ui/theme.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cstddef>

namespace hba::host {

inline juce::Font studioFont(const visage::EmbeddedFile& file, float points) {
    return juce::Font(
        juce::FontOptions(juce::Typeface::createSystemTypefaceFor(file.data, static_cast<std::size_t>(file.size)))
            .withPointHeight(points));
}

// Filled as outlines, as Visage draws text: macOS thickens light text on dark. Text with a character `font` has not (an
// emoji in a player's preset name) is JUCE's to draw, which has the system's fonts and their colours.
inline void drawStudioText(juce::Graphics& g, const juce::GlyphArrangement& glyphs, const juce::Font& font,
                           const juce::String& text) {
    const auto typeface = font.getTypefacePtr();
    for (const auto character : text)
        if (character >= ' ' && !typeface->getNominalGlyphForCodepoint(character)) {
            glyphs.draw(g);
            return;
        }
    juce::Path outlines;
    glyphs.createPath(outlines);
    g.fillPath(outlines);
}

} // namespace hba::host
