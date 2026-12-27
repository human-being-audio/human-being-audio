// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The factory presets Cutline renamed, by what its sessions and favourites saved before. A scene keeps its
// pattern's hits, not its name, so a renamed pattern needs no entry.
#pragma once

#include <hba/core/renamed_name.h>

#include <array>

namespace cl {

inline constexpr std::array<hba::core::Renamed, 3> kRenamedPresets{{
    {"Amen", "Jungle Break"},
    {"Think", "Funk Break"},
    {"Strike Body: Amen Ghosts", "Strike Body: Jungle Ghosts"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 3> kRenamedFavourites{{
    {"Jungle/Amen", "Jungle/Jungle Break"},
    {"Jungle/Think", "Jungle/Funk Break"},
    {"Strike Body/Strike Body: Amen Ghosts", "Strike Body/Strike Body: Jungle Ghosts"},
}};

} // namespace cl
