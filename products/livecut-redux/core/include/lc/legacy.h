// SPDX-License-Identifier: GPL-3.0-or-later
// What Livecut Redux 2.0 saved, as this version plays it. 2.0's parameters are those of src/Parameters.cpp at the
// livecut-redux/v2.0.4 tag, each by its own id and in its own units. On the Classic surface each one has a parameter
// here (Swing's 50..75 is 0.5..0.75). On the Pad surface, what played was the pad's program at its X and Y (2.0's
// engine::mapPad, carried here as it was), so that is what a converted Pad session or preset is set to.
#pragma once

#include "lc/params.h"
#include "lc/preset.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace lc {

// 2.0's parameters by its own ids, as its session held them: a choice as its index, a toggle as 0 or 1.
using LegacyValues = std::map<std::string, float, std::less<>>;

// The parameters a session 2.0 saved plays with. A Pad session plays Held: Cut and Latch carry the pad's touch and
// hold, as the pad cut only while touched or held.
Params convertLegacySession(const LegacyValues& values);

// A preset file 2.0 wrote: a flat object with its name, its category and its parameters by 2.0's ids (a choice by
// its name), with no "format" and no "version". A Pad preset plays Always, in the Perform category, as the factory's
// Pad presets became.
std::optional<PresetData> parseLegacyPreset(std::string_view json, std::string* error = nullptr);

} // namespace lc
