// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Browser.h"
#include <hba/host/about_page.h>

namespace kd {
// What the About page says: the logotype, the tile, one sentence of headline and one of body.
hba::host::StudioAboutConfig aboutKindred();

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
