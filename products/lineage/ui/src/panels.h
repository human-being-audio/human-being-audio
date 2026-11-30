// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "controls.h"

#include <hba/ui/panel.h>

#include <memory>

namespace ln::ui {

using Panel = hba::ui::StudioPanel<Context>;

Params paramsOf(const Model& model);
LaneCurves curvesOf(const Model& model);

std::unique_ptr<Panel> makeStrataRibbon(Context& context);
std::unique_ptr<Panel> makePlayPanel(Context& context);
std::unique_ptr<Panel> makeStudioStage(Context& context);
std::unique_ptr<Panel> makeStudioDeck(Context& context);
std::unique_ptr<Panel> makeMovementPanel(Context& context);

} // namespace ln::ui
