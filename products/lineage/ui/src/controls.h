// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "theme.h"

#include <hba/ui/controls.h>

namespace ln::ui {

using ParamFrame = hba::ui::ParamFrameBase<Context, ParamId, ParamSpec, ParamKind>;
using Knob = hba::ui::StandardKnob<ParamFrame>;
using Row = hba::ui::StandardRow<ParamFrame, ParamKind>;
using Chip = hba::ui::StandardChip<ParamFrame>;

// Lineage's pill look: slightly lighter active fill and border than the shared default.
inline constexpr hba::ui::PillStyle kPillStyle{0.85f, 0.92f, 0.16f, 0.95f, 0.48f, colour::onColour};
using PillButton = hba::ui::PillButton<Context, kPillStyle>;

} // namespace ln::ui
