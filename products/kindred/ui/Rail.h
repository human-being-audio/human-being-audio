// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"

namespace kd::ui {
struct Highlight {
    Id hover = none, playing = none;
    float progress = -1;
};
class SoundList;

// The right rail: the pinned sound on top, then three pages, Nearby, Results and Starred, and a line of key hints.
class Rail final : public juce::Component {
  public:
    Rail(Browser& browser, Highlight& state);
    ~Rail() override;
    void refresh();
    void resized() override;
    void paint(Canvas& g) override;
    void refreshPlayback(Id previous);
    void setLight(Colour c);
    enum Page { nearbyPage, resultsPage, starredPage };
    void page(Page p);
    Page page() const { return shown; }
    SoundList& results() { return *list; }
    std::function<void(Id)> onHover;
    std::function<void()> showInfo;

  private:
    Browser& browser;
    Highlight& state;
    Action play, previous, next, details, star, sorter;
    std::array<Action, 8> auditions, pins;
    Segments pages, focus;
    std::unique_ptr<SoundList> list;
    Page shown = nearbyPage;
    Colour light = ink;
    void drawItem(Canvas& g, Rect r, Id slot, bool over);
    void showSortMenu();
};
} // namespace kd::ui
