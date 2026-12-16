// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Browser.h"

namespace kd {
class Editor final : public juce::AudioProcessorEditor {
  public:
    explicit Editor(Processor& processor);
    ~Editor() override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

  private:
    struct View;
    std::unique_ptr<View> view;
};
} // namespace kd
