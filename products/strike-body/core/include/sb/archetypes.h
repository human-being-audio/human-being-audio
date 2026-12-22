// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sb/params.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace sb {

// Starting points. Kicks are Kick Stencil's: Strike Body starts snares, claps, metals, toms and percussion.
enum class Archetype : std::uint8_t { snare = 0, clap = 1, metal = 2, tom = 3, perc = 4 };
inline constexpr std::array<Archetype, 5> kArchetypes{Archetype::snare, Archetype::clap, Archetype::metal,
                                                      Archetype::tom, Archetype::perc};

struct ArchetypeRecipe {
    std::string_view name;
    Params params;
};

// A starting point's parameters (before Auto-Align: callers align them, as the plugin does).
ArchetypeRecipe makeArchetypeRecipe(Archetype kind) noexcept;

} // namespace sb
