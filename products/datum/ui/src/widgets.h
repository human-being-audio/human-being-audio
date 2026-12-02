// SPDX-License-Identifier: AGPL-3.0-or-later
// Datum's own editors, for data that is not a host parameter: the kit's slots and the step pattern (Compose),
// and the kick's drawn pitch and amplitude curves. Candidates for the kit once a second product needs them.
#pragma once

#include "theme.h"

#include <visage/ui.h>

#include <memory>

namespace dt::ui {

// The 16 or 32 steps: drag up a step to set its velocity (to the bottom clears it), double-click to clear, click
// its letter to cycle the slot it plays, right-click for a ratchet (1, 2, 3 hits). Each edit is one undo step.
std::unique_ptr<visage::Frame> makeStepGrid(Context& context);

// The four kit slots, A to D, each a set of offsets on the kick (tune, length, click, drive, level). Click a
// slot's name to make it the active one and hear it; drag a value up or down (Shift: fine), double-click to
// reset, the wheel steps it.
std::unique_ptr<visage::Frame> makeSlotTable(Context& context);

// The kick's pitch curve (in the light) and amplitude curve (in ink) over its length: drag a point, drag a
// line to bend it, double-click to add a point (to the nearer curve) or remove one, right-click a point to
// remove it (an end point cycles its segment's shape).
std::unique_ptr<visage::Frame> makeEnvelopeEditor(Context& context);

} // namespace dt::ui
