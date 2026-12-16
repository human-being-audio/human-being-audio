// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"

namespace kd::ui {
class Header final : public juce::Component {
  public:
    Header(Processor& p, Browser& browser);
    ~Header() override;
    void paint(Canvas& g) override;
    void resized() override;
    void refresh();
    void find();
    void clear();
    bool editing() const { return search.hasKeyboardFocus(true); }
    std::function<void()> open, help, about, leave;

  private:
    class Volume final : public Navigable<juce::Slider> {
      public:
        void paint(Canvas& g) override;
        bool keyPressed(const juce::KeyPress& key) override;
        bool dragging = false;
    };
    Processor& processor;
    Browser& browser;
    juce::Image logo;
    Action brand, folder, mute, guide, clearButton;
    juce::TextEditor search;
    Volume volume;
    juce::SliderParameterAttachment connection;
    double unmute = -9;
};
} // namespace kd::ui
