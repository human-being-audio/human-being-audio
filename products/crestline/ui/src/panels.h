// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/graph.h>
#include <hba/kit/top_bar.h>

#include <functional>
#include <memory>

namespace cr::ui {

class Pictured;

class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_;
};

std::unique_ptr<Panel> makeStage(Context& context, std::shared_ptr<Pictured> pictured);
std::unique_ptr<Panel> makeDeck(Context& context, std::shared_ptr<Pictured> pictured);
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace cr::ui
