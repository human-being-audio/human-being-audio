// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Recording.h"
#include "Zone.h"

namespace afterbar {
// The last line of the editor: what just happened, and whether it went wrong.
class StatusLine final : public Zone {
  public:
    StatusLine(const juce::String& status, const bool& failed, const Recording& capture)
        : text(status), problem(failed), recording(capture) {}

  private:
    void draw(juce::Graphics& g) override {
        if (text.isEmpty() && !recording.active())
            return;
        g.setColour(recording.active() ? recording.colour() : problem ? juce::Colour(0xffff907c) : accent);
        g.fillEllipse(23, 15, 6, 6);
        label(g, text, area().withTrimmedLeft(40).withTrimmedRight(24), 14, problem ? juce::Colour(0xffffa190) : ink);
    }
    const juce::String& text;
    const bool& problem;
    const Recording& recording;
};
} // namespace afterbar
