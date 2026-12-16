// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/touch.h"

#include "hba/kit/mod.h"

namespace hba::kit {

void TouchAudition::chipDown(Chip chip, const visage::MouseEvent& e, Context& ctx, visage::Frame& frame) {
    if (chipPress(chip, e) == Pressed::menu) {
        const int param = chip == Chip::play ? setup_.touchPlay : setup_.holdParam;
        if (param >= 0)
            showControlMenu(ctx, frame, param, e.position);
    }
    frame.redraw();
}

} // namespace hba::kit
