// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence-only modulation facts the kit does not need: menu groups by destination and the deck page
// that edits each source.
#pragma once

#include "theme.h"

namespace vl::ui {

const char* destGroup(ModDest dest);
// The deck page that edits a source (the matrix for those without one of their own).
MotionTab sourcePage(int source);

} // namespace vl::ui
