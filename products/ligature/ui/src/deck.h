// SPDX-License-Identifier: AGPL-3.0-or-later
// The deck's pages, one file per family. Every page follows the studio's grammar (hba/kit/page.h): its choices down
// the left under a plain role line, the picture in the centre (the control), its values compact on the right.
#pragma once

#include "panels.h"

#include <hba/kit/controls.h>
#include <hba/kit/page.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lg::ui {

using Page = hba::kit::PageOf<Context>;

std::unique_ptr<Page> performPage(Context& ctx);
std::unique_ptr<Page> sectionPage(Context& ctx);
std::unique_ptr<Page> bridgePage(Context& ctx);
std::unique_ptr<Page> harmonyPage(Context& ctx);
std::unique_ptr<Page> partPage(Context& ctx, Role role);
std::unique_ptr<Page> groovePage(Context& ctx);
std::unique_ptr<Page> motionPage(Context& ctx, int motion);
std::unique_ptr<Page> matrixPage(Context& ctx);
std::unique_ptr<Page> responsesPage(Context& ctx);

// A row of quiet text buttons, left to right, for the left column (Page::leftFrame).
class ButtonRow final : public visage::Frame {
  public:
    explicit ButtonRow(Context& ctx) : ctx_(ctx) {}
    hba::kit::TextButton& add(std::string label, std::function<void()> onClick, float designWidth = 0.0f);
    void resized() override;

  private:
    Context& ctx_;
    std::vector<std::unique_ptr<hba::kit::TextButton>> buttons_;
    std::vector<float> widths_;
};

// The song's section index of the item in focus, the bridge's when it is one, or -1.
int focusedSection(const Context& ctx);
int focusedBridge(const Context& ctx);

} // namespace lg::ui
