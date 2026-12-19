// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Roll.h"
#include <hba/host/about_page.h>

namespace afterbar {

// The dot grid beside the name, drawn in the design space's masthead; the grid's dots span 15 to 37.6 down.
inline void logotype(juce::Graphics& g) {
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) {
            bool on = i + j == 3;
            g.setColour(on ? ink : quiet.withAlpha(.7f));
            g.fillEllipse(22.f + i * 6, 15.f + j * 6, on ? 4.6f : 3.6f, on ? 4.6f : 3.6f);
        }
    label(g, "afterbar", {56, 0, 98, 51}, 21, ink, true);
}

inline void masthead(juce::Graphics& g) {
    logotype(g);
    label(g, JucePlugin_VersionString, {145, 2, 43, 51}, 12, quiet);
}

// The masthead as a control: it opens the About page. The editor and the first screen each place one.
class Wordmark final : public juce::Button {
  public:
    Wordmark() : juce::Button("About") {
        setComponentID("About");
        setTitle(juce::String("About ") + hba::product::name);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setBounds(14, 9, 178, 34);
    }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        auto box = getLocalBounds().toFloat();
        if (over || down) {
            g.setColour(ink.withAlpha(down ? .09f : .05f));
            g.fillRoundedRectangle(box, 4);
        }
        if (hasKeyboardFocus(true)) {
            g.setColour(ink);
            g.drawRoundedRectangle(box.reduced(1), 4, 1);
        }
        g.addTransform(juce::AffineTransform::translation(float(-getX()), float(-getY())));
        masthead(g);
    }
};

inline hba::host::StudioAboutConfig aboutConfig() {
    constexpr float left = 22, top = 15, height = 22.6f;
    const float width = 56 - left + juce::GlyphArrangement::getStringWidth(font(21, true), "afterbar");
    auto cfg = hba::host::kitAboutConfig(width / height);
    cfg.backgroundArgb = ground.getARGB();
    cfg.headlineArgb = ink.getARGB();
    cfg.monogramData = AfterbarArt::afterbartile_svg; // the app icon's tile (brand/build.py), as every product's About
    cfg.monogramSize = static_cast<std::size_t>(AfterbarArt::afterbartile_svgSize);
    cfg.paintWordmark = [](juce::Graphics& g, juce::Rectangle<float> area) {
        g.addTransform(juce::AffineTransform::translation(-left, -top)
                           .scaled(area.getHeight() / height)
                           .translated(area.getX(), area.getY()));
        logotype(g);
    };
    cfg.accessibilitySuffix = ". Experimental MIDI composer. Requests go to OpenAI with your own API key, which OpenAI "
                              "bills. It calls GPT-6.3 Astra.";
    cfg.headline = "Experimental MIDI composer";
    cfg.body = "Projects, editing, arpeggios, audition and MIDI export work offline. Analysis and generation send your "
               "selected music and brief to OpenAI using your own API key; OpenAI bills the usage. Afterbar calls "
               "GPT-6.3 Astra.";
    return cfg;
}

} // namespace afterbar
