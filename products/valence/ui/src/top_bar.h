// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "anim.h"
#include "controls.h"

#include <functional>
#include <string>

namespace vl::ui {

class TopBar final : public visage::Frame, public Live {
  public:
    TopBar(Context& ctx, std::function<void()> showAbout);
    ~TopBar() override;

    void tick() override;
    void resized() override;
    void draw(visage::Canvas& canvas) override;

  private:
    void showPresetMenu();

    Context& context_;
    TextButton wordmark_, prev_, name_, next_, slotA_, slotB_, undo_, redo_;
    std::string shownPreset_, category_, number_;
    float peakL_ = -96.0f, peakR_ = -96.0f;
    float drawnKey_ = 0.0f;
    Smooth libraryOpen_;
};

} // namespace vl::ui
