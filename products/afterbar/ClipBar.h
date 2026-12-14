// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Zone.h"

namespace afterbar {
// The selected clip's row: the takes either side of it, its name, and what can be done with it.
class ClipBar final : public Zone {
  public:
    juce::TextButton takeLeft, takeRight, promote, join, clear;
    juce::TextEditor title;

    ClipBar() {
        button(takeLeft, "Previous take").setButtonText("<");
        takeLeft.setTooltip("Previous take   [     Keeps the current playback position.");
        button(takeRight, "Next take").setButtonText(">");
        takeRight.setTooltip("Next take   ]     Keeps the current playback position.");
        field(title, "Name", "Name", 30);
        button(promote, "Use as A");
        button(join, "Join");
        button(clear, "Clear");
    }

  private:
    void layout() override {
        for (auto [c, x, w] : {std::tuple<juce::Component*, int, int>{&takeLeft, 22, 26},
                               {&title, 52, 131},
                               {&takeRight, 187, 26},
                               {&promote, 226, 73},
                               {&join, 303, 45},
                               {&clear, 352, 49}})
            place(*c, {x, 0, w, 28});
    }
};
} // namespace afterbar
