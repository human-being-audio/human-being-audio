// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Recording.h"
#include "Zone.h"

namespace afterbar {
// The last line of the editor: what just happened, whether it went wrong, and at most one thing to do about it.
class StatusLine final : public Zone {
  public:
    StatusLine(const juce::String& status, const bool& failed, const Recording& capture)
        : text(status), problem(failed), recording(capture) {
        button(action, "Status action").setVisible(false);
    }
    juce::TextButton action;
    void offer(const juce::String& what) {
        action.setButtonText(what);
        action.setTooltip(what);
        action.setVisible(true);
        layout();
        repaint();
    }
    void withdraw() {
        if (!action.isVisible())
            return;
        action.setVisible(false);
        repaint();
    }

  private:
    int actionWidth() const { return juce::GlyphArrangement::getStringWidthInt(font(14), action.getButtonText()) + 32; }
    void layout() override { place(action, {designWidth - 24 - actionWidth(), 5, actionWidth(), 27}); }
    void draw(juce::Graphics& g) override {
        if (text.isEmpty() && !recording.active())
            return;
        g.setColour(recording.active() ? recording.colour() : problem ? juce::Colour(0xffff907c) : accent);
        g.fillEllipse(23, 15, 6, 6);
        const int right = action.isVisible() ? 24 + actionWidth() + 16 : 24;
        label(g, text, area().withTrimmedLeft(40).withTrimmedRight(right), 14,
              problem ? juce::Colour(0xffffa190) : ink);
    }
    const juce::String& text;
    const bool& problem;
    const Recording& recording;
};
} // namespace afterbar
