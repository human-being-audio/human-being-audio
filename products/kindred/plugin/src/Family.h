// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Library.h"
#include <array>
#include <cstdint>

namespace kd {
// The thirteen families the map colours, the legend filters and the rail names. The model's seventeen labels fold
// into them: open and closed hats are one family, and so are its three synth labels.
enum class Family { kicks, snares, claps, hats, toms, percussion, bass, synths, piano, harp, wind, guitar, pitched };
inline constexpr std::size_t kFamilies = 13;
inline constexpr std::array<const char*, kFamilies> familyNames{"Kicks",      "Snares", "Claps",  "Hats",  "Toms",
                                                                "Percussion", "Bass",   "Synths", "Piano", "Harp",
                                                                "Winds",      "Guitar", "Pitched"};
inline constexpr std::uint32_t kAllFamilies = (1u << kFamilies) - 1;
inline constexpr std::uint32_t familyBit(Family f) { return 1u << static_cast<unsigned>(f); }

inline Family family(const Sound& s) {
    using enum Family;
    static constexpr std::array<Family, 17> groups{kicks,      snares, claps,  hats,   hats,   toms,
                                                   percussion, bass,   synths, synths, synths, piano,
                                                   harp,       wind,   guitar, bass,   pitched};
    static_assert(groups.size() == kRoles.size(), "Give every model label a family");
    return groups[s.label()];
}

// How the results list is ordered. Map order walks the map along a space-filling curve, so sounds that sit
// together on the map sit together in the list.
enum class Sort { map, name, family, length };
inline constexpr std::array<const char*, 4> sortNames{"Map order", "Name", "Family", "Length"};
} // namespace kd
