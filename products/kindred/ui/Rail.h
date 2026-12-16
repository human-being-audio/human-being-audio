// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"

namespace kd::ui {
struct Highlight {
    Id hover = none, playing = none;
    float progress = -1;
};

class Rail final : public juce::Component {
  public:
    Rail(Browser& browser, Highlight& state);
    void refresh();
    void resized() override;
    void paint(Canvas& g) override;
    void refreshPlayback(Id previous);
    std::function<void(Id)> onHover;
    std::function<void()> showInfo;

  private:
    Browser& browser;
    Highlight& state;
    Action play, previous, next, details;
    std::array<Action, 8> auditions, pins;
    Segments focus;
    void drawItem(Canvas& g, Rect r, Id slot, bool over);
};
} // namespace kd::ui
