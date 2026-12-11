// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/touch.h"

#include "hba/kit/mod.h"

namespace hba::kit {

void TouchAudition::chipDown(Chip chip, const visage::MouseEvent& e, Context& ctx, visage::Frame& frame) {
    if (chipPress(chip, e) == Pressed::menu)
        showControlMenu(ctx, frame, setup_.touchPlay, e.position);
    frame.redraw();
}

} // namespace hba::kit
