// SPDX-License-Identifier: AGPL-3.0-or-later
// What Pole Field 1.1 saved, as this version plays it. 1.1's parameters are those of core/include/pf/params.h at the
// pole-field/v1.1.3 tag, each by its own id and in its own units.
//
// Its four lanes become the four Motion modulators, each with a route to the lane's target. A full-depth lane moved
// its target by the target's span (1.1's kLaneSpans) where a route at full amount moves it by the destination's
// reach, so a route's amount is the lane's depth times span over reach. A lane shaped Env, or following one, played
// the envelope follower times Motion: it becomes an Env route with Motion in its amount, and its modulator is off.
// Pitch tracking becomes a Key route to Freq. Glide and the follower's attack and release were time constants and
// are now times to 90%, ln 10 of them (kFollowerTimeConstants). The macros, which 1.1 didn't have, are a new
// Pole Field's, at rest.
#pragma once

#include "pf/preset.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace pf {

// 1.1's parameters by its own ids, as its session held them: a choice as its index, a toggle as 0 or 1.
using LegacyValues = std::map<std::string, float, std::less<>>;

// The parameters, routes, curves and macros a 1.1 session plays with. `laneCurves` holds the session's drawn curves
// ("lane1Curve".."lane4Curve"), the defaults where it had none.
Preset convertLegacySession(const LegacyValues& values, const ModCurves& laneCurves);

// A preset file 1.1 wrote: a flat object with its name, its category, its parameters by 1.1's ids (a choice by its
// name), its lanes' drawn curves and its imprint, and no "version".
std::optional<Preset> parseLegacyPreset(std::string_view json, std::string* error = nullptr);

} // namespace pf
