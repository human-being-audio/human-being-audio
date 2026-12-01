// SPDX-License-Identifier: AGPL-3.0-or-later
// The editor's parts. Each is a kit panel whose context is Ligature's own.
#pragma once

#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/top_bar.h>

#include <functional>
#include <memory>

namespace lg::ui {

// A frame that ticks with the editor and owns its children, seeing Ligature's context.
class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_; // the kit's, as Ligature's
};

std::unique_ptr<Panel> makeStage(Context& context); // the song strip and the score of the item in focus
std::unique_ptr<Panel> makeDeck(Context& context);  // the focused page
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace lg::ui
