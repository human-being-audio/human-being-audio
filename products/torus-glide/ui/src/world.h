// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage's performance surface: the XY world you drag to play, over the manifold the engine plays (the
// Spiral's barber pole, the Copedent's five ribbons, the Möbius' wrapped copies), drawn on the manifold's own
// cycle with the playhead where the engine is.
#pragma once

#include "panels.h"

#include <array>
#include <string>

namespace tg::ui {

// What a world's X and Y do now, read from the pad: "Velocity", "+1.50×". `amount` is how far the world is in (the
// engine's smoothed touch): what it adds scales with it, and what it sets outright reads "—" while the pad rests.
struct PadReadout {
    std::string xLabel, xValue, yLabel, yValue;
};
PadReadout padReadout(int program, int mode, float x01, float y01, double amount);

// The six worlds' names, in the order of the padProgram choice.
inline constexpr std::array<const char*, kPadProgramCount> kWorldNames{"Spiral",
                                                                       "M\xc3\xb6"
                                                                       "bius",
                                                                       "Copedent",
                                                                       "Abyss",
                                                                       "Risset",
                                                                       "Void"};

// Picks the world the pad plays, in one undo step. The Spiral, Möbius and Copedent worlds bring their mode with them
// (Möbius one of its own voicing packs, unless the chords are the player's own); Abyss, Risset and Void play on
// whatever mode is set.
void pickWorld(Context& ctx, int world);

std::unique_ptr<Panel> makeWorld(Context& context);

} // namespace tg::ui
