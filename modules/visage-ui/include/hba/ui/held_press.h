// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace hba::ui {

// A finger held still opens the menu of what it presses. A press that sounds for as long as it is held has nothing to
// hold for: it says so here while the control takes it, and TouchRouter reads it straight after.
struct HeldPress {
    static inline bool sounds = false;
};

} // namespace hba::ui
