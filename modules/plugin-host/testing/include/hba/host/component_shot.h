// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: how much of a picture of a component is drawn in one colour, and a copy of it to look at.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdlib>

namespace hba::host {

inline int pixelsOf(const juce::Image& shot, unsigned argb) {
    const juce::Image::BitmapData pixels(shot, juce::Image::BitmapData::readOnly);
    const juce::Colour wanted(argb);
    const auto alike = [](juce::uint8 a, juce::uint8 b) { return std::abs(int(a) - int(b)) <= 3; };
    int found = 0;
    for (int y = 0; y < pixels.height; ++y)
        for (int x = 0; x < pixels.width; ++x) {
            const auto p = pixels.getPixelColour(x, y);
            found += p.getAlpha() == 255 && alike(p.getRed(), wanted.getRed()) &&
                             alike(p.getGreen(), wanted.getGreen()) && alike(p.getBlue(), wanted.getBlue())
                         ? 1
                         : 0;
        }
    return found;
}

// Set HBA_MENU_PNG to a folder to look at the pictures the tests take.
inline void keepShot(const juce::Image& shot, const juce::String& name) {
    const auto folder = juce::SystemStats::getEnvironmentVariable("HBA_MENU_PNG", {});
    if (folder.isEmpty())
        return;
    juce::FileOutputStream out{juce::File(folder).getChildFile(name + ".png")};
    out.setPosition(0);
    out.truncate();
    juce::PNGImageFormat().writeImageToStream(shot, out);
}

} // namespace hba::host
