// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9-only modulation facts the kit does not need: menu groups by destination and the deck page
// that edits each source.
#pragma once

#include "theme.h"

namespace vl::ui {

const char* destGroup(ModDest dest);
// The deck page that edits a source (the matrix for those without one of their own).
MotionTab sourcePage(int source);

} // namespace vl::ui
