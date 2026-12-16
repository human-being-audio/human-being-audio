// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"

namespace kd::ui {
class Guide final : public juce::Component {
  public:
    explicit Guide(Browser& browser);
    void show(bool details);
    void hide();
    void paint(Canvas& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress& k) override;
    std::function<void()> onDismiss;
    std::function<void()> choose;
    std::function<void()> about;

  private:
    Browser& browser;
    Action dismiss, contrast, motion, rescan, load, kit, product;
    juce::TextEditor report;
    bool info = false;
    Action notes, overview, previous, next, copy;
    std::shared_ptr<const Library> snapshot;
    Text summary;
    Id offset{};
    void page(Id first);
    juce::Rectangle<int> sheet() const;
    Text details() const;
};
} // namespace kd::ui
