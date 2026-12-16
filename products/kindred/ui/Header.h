// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"

namespace kd::ui {
// The top bar: the logotype (About), the view tabs the editor places over it, the map's name and count (Sound
// maps), search, the audition level as a tape and help. While a map is built its progress replaces the count and a
// one-pixel line runs along the bar's foot.
class Header final : public juce::Component {
  public:
    Header(Processor& p, Browser& browser);
    ~Header() override;
    void paint(Canvas& g) override;
    void resized() override;
    void refresh();
    // Repaints only what scan progress changes. Returns true while a map is being built.
    bool poll();
    void find();
    void clear();
    void setLight(Colour c);
    // What a map being built is doing now.
    static Text describe(const ScanState& state);
    bool editing() const { return search.hasKeyboardFocus(true); }
    std::function<void()> open, help, about, leave;
    static constexpr int height = top, tabsX = 150;

  private:
    class Volume final : public Navigable<juce::Slider> {
      public:
        void paint(Canvas& g) override;
        bool keyPressed(const juce::KeyPress& key) override;
        void mouseEnter(const juce::MouseEvent& e) override;
        void mouseExit(const juce::MouseEvent& e) override;
        bool dragging = false;
        Colour light = ink;
    };
    Processor& processor;
    Browser& browser;
    Action brand, folder, mute, guide, clearButton;
    juce::TextEditor search;
    Volume volume;
    juce::SliderParameterAttachment connection;
    double unmute = -9;
    Text progress;
    float fraction = -1;
    Text title() const;
};
} // namespace kd::ui
