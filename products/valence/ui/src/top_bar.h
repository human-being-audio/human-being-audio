// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "controls.h"

#include <visage/widgets.h>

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
    void drawWordmark(visage::Canvas& canvas);

    Context& context_;
    visage::Button wordmark_;
    PillButton prevPreset_;
    PillButton presetName_;
    PillButton nextPreset_;
    PillButton undo_;
    PillButton redo_;
    PillButton ab_;
    std::string shownPreset_;
};

} // namespace vl::ui
