// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Drum lanes, kit note maps and pad labels. The pattern data itself lives in cl/groove.h.
#pragma once

#include "cl/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace cl {

inline constexpr int kDrumLaneCount = hba::core::drums::padCount;

// Pad MIDI: MIDI notes 60 to 65 (C4 to F4, with C4 = 60 like every note name Cutline shows) engage the programs in
// this order.
inline constexpr std::array<std::string_view, kPerfPadCount> kPerfPadHints{"C4", "C#4", "D4", "D#4", "E4", "F4"};

inline constexpr auto kKitNoteMaps = [] {
    std::array<std::array<std::int8_t, kDrumLaneCount>, kNoteMapCount> result{};
    for (std::size_t i = 0; i < result.size(); ++i)
        result[i] = hba::core::drums::layouts[i].keys;
    return result;
}();
using hba::core::drums::effectiveLaneMidiNote;
using hba::core::drums::kitLaneName;

std::string midiNoteLabel(int midiNote);

} // namespace cl
