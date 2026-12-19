// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Roll.h"

namespace afterbar {
// A setting that is on or off, said as what it does: a box that takes a tick, and its words beside it.
class Tick final : public juce::ToggleButton {
    void paintButton(juce::Graphics& g, bool over, bool) override {
        const bool on = getToggleState();
        const float alpha = isEnabled() ? 1.f : .55f;
        const juce::Rectangle<float> box{1.f, float(getHeight()) / 2.f - 8.f, 16.f, 16.f};
        if (on) {
            g.setColour(accent.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(box, 3.f);
            juce::Path check;
            check.startNewSubPath(box.getX() + 4.f, box.getCentreY() + .5f);
            check.lineTo(box.getX() + 7.f, box.getCentreY() + 3.5f);
            check.lineTo(box.getRight() - 3.5f, box.getY() + 4.5f);
            g.setColour(ground);
            g.strokePath(check,
                         juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        } else {
            g.setColour((over ? muted : quiet).withMultipliedAlpha(alpha));
            g.drawRoundedRectangle(box.reduced(.5f), 3.f, 1.2f);
        }
        if (hasKeyboardFocus(false)) {
            g.setColour(ink);
            g.drawRoundedRectangle(box.expanded(2.5f), 4.5f, 1.f);
        }
        label(g, getButtonText(), getLocalBounds().withTrimmedLeft(27), 14, isEnabled() ? ink : muted);
    }
};
} // namespace afterbar
