// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "controls.h"

#include <hba/ui/panel.h>

#include <memory>

namespace pv::ui {

using Panel = hba::ui::StudioPanel<Context>;

std::unique_ptr<visage::Frame> makeStagePanel(Context& context);
std::unique_ptr<visage::Frame> makeColorPanel(Context& context);
std::unique_ptr<visage::Frame> makeLatticePanel(Context& context);
std::unique_ptr<Panel> makeMovementPanel(Context& context);

} // namespace pv::ui
