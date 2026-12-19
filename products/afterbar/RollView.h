// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "InstrumentSound.h"
#include "Zone.h"

namespace afterbar {
// The piano roll, with the sound strip along its foot when the clip has notes to print or the preview has prints.
class RollView final : public Zone {
  public:
    InstrumentSound sound;
    Roll roll;

    RollView() {
        add(sound, "Instrument sound");
        add(roll, "Piano roll").setBufferedToImage(true);
        roll.setWantsKeyboardFocus(true);
        roll.setHelpText("Drag a note to move it, or its right edge to stretch it. Arrows edit pitch and timing; with "
                         "Option, velocity and length. Click the bar ruler to play from there.");
    }
    // The roll gives the strip its foot only while the strip shows, so it is laid out again when that changes.
    void layout() override {
        auto strip = area().reduced(22, 0);
        place(sound, strip.removeFromBottom(36));
        place(roll, sound.isVisible() ? strip.withTrimmedBottom(3) : area().reduced(22, 0));
    }
};
} // namespace afterbar
