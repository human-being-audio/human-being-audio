// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/touch.h"

#include "hba/kit/controls.h"
#include "hba/kit/mod.h"

namespace hba::kit {

struct TouchAudition::ChipLift {
    LiftedPress press;
    Chip chip = Chip::play;
};

void TouchAudition::chipDown(Chip chip, const visage::MouseEvent& e, Context& ctx, visage::Frame& frame) {
    const int param = chip == Chip::play ? setup_.touchPlay : setup_.holdParam;
    if (ctx.touch && param >= 0 && !e.shouldTriggerPopup()) {
        if (!lift_) {
            lift_ = std::make_shared<ChipLift>();
            frame.onMouseUp() += [this, &frame](const visage::MouseEvent& up) {
                if (const auto pressed = lift_->press.lift(frame, up)) {
                    chipPress(lift_->chip, *pressed);
                    frame.redraw();
                }
            };
        }
        lift_->chip = chip;
        lift_->press.keep(ctx, e);
        return;
    }
    if (chipPress(chip, e) == Pressed::menu)
        showControlMenu(ctx, frame, param, e.position);
    frame.redraw();
}

} // namespace hba::kit
