// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's parts. Each is a kit panel whose context is Cutline's own.
#pragma once

#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/top_bar.h>

#include <functional>
#include <memory>

namespace cl::ui {

// A frame that ticks with the editor and owns its children, seeing Cutline's context.
class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_; // the kit's, as Cutline's
};

std::unique_ptr<Panel> makeStage(Context& context); // the grid, the stations and the drag-out corner
std::unique_ptr<Panel> makeDeck(Context& context);  // the focused page
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace cl::ui
