// SPDX-License-Identifier: GPL-3.0-or-later
// The factory presets Livecut Redux renamed, by what its sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace lc {

// Choice parameters whose choices moved into another parameter (`reader` merged into `procedure`, with
// `Cut` keeping the chosen procedure and `Grain`/`Tape` becoming peer modes).
inline constexpr std::array<hba::core::Renamed, 1> kRenamedParams{{
    {"reader", "procedure"},
}};

inline constexpr std::array<hba::core::Renamed, 1> kRenamedLabels{{
    {"Cut", "CutProc11"},
}};

inline constexpr std::array<hba::core::Renamed, 4> kRenamedPresets{{
    {"Squarepusher Fill", "Jungle Fill"},
    {"Amen 172 Chopper", "Break 172 Chopper"},
    {"Folded Amen", "Folded Break"},
    {"Soft Bounce Amen Rail", "Soft Bounce Break Rail"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 4> kRenamedFavourites{{
    {"Jungle/Squarepusher Fill", "Jungle/Jungle Fill"},
    {"Jungle/Amen 172 Chopper", "Jungle/Break 172 Chopper"},
    {"Neuro/Folded Amen", "Neuro/Folded Break"},
    {"Neuro/Soft Bounce Amen Rail", "Neuro/Soft Bounce Break Rail"},
}};

} // namespace lc
