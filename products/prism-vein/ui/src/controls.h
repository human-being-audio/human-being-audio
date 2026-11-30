// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "theme.h"

#include <hba/ui/controls.h>

namespace pv::ui {

using ParamFrame = hba::ui::ParamFrameBase<Context, ParamId, ParamSpec, ParamKind>;
using Knob = hba::ui::StandardKnob<ParamFrame>;
using Row = hba::ui::StandardRow<ParamFrame, ParamKind>;
using Chip = hba::ui::StandardChip<ParamFrame>;

// Accent pill (filled when active, tinted outline on hover); PV's ink on lit pills is colour::onColour.
static_assert(hba::ui::PillStyle{}.activeInk == colour::onColour);
using PillButton = hba::ui::PillButton<Context>;

// Large sculptural luminous dial for the 6 hero macros in COLOR: a slightly larger minimum dial, deeper well
// and smaller readout than the shared default.
inline constexpr hba::ui::HeroKnobStyle kHeroKnobStyle{38.0f, 0.74f, 12.4f};
using HeroKnob = hba::ui::HeroKnob<ParamFrame, kHeroKnobStyle>;

} // namespace pv::ui
