// SPDX-License-Identifier: AGPL-3.0-or-later
// Precision dark-obsidian & phase-coded acoustic palette for Datum.
#pragma once

#include "dt/ui/model.h"

#include <hba/ui/theme.h>

#include <algorithm>
#include <array>

namespace dt::ui {

using hba::ui::drawCurve;
using hba::ui::drawLabel;
using hba::ui::drawPanel;
using hba::ui::font;
using hba::ui::Live;
using hba::ui::Weight;

using Context = hba::ui::StudioContext<Model>;

namespace colour {
using hba::ui::colour::edge;
using hba::ui::colour::panel;
using hba::ui::colour::raised;
using hba::ui::colour::text;
using hba::ui::colour::textDim;
using hba::ui::colour::textFaint;
using hba::ui::colour::track;
using hba::ui::colour::window;
using hba::ui::colour::withAlpha;

inline constexpr unsigned sub = 0xff3ee5a0u;       // Phase-locked Sub emerald (CORE / Zero-X)
inline constexpr unsigned impact = 0xff38e8ffu;    // Electric cyan (IMPACT / Click / Amp curve)
inline constexpr unsigned body = 0xfff5a638u;      // Warm amber (SHAPE / Pitch curve / Drive)
inline constexpr unsigned sidechain = 0xffa884ffu; // Iris violet (MASTER / Sub-Link / Slot D)
inline constexpr unsigned alert = 0xffff5d5du;     // Peak / clip / GR
inline constexpr unsigned onColour = 0xff090c12u;  // Dark crisp ink on active pills

inline constexpr std::array<unsigned, kKitSlots> slotPalette{
    sub,       // A · Main
    impact,    // B · Ghost
    body,      // C · Double
    sidechain, // D · Sub
};

inline unsigned slotAccent(int slot) {
    return slotPalette[static_cast<std::size_t>(std::clamp(slot, 0, kKitSlots - 1))];
}
} // namespace colour

namespace metric {
using namespace hba::ui::metric;
}

namespace type {
using namespace hba::ui::type;
}

} // namespace dt::ui
