// SPDX-License-Identifier: AGPL-3.0-or-later
// Modulation route solver: the chord paths a bridge can take from one key to another.
#pragma once

#include "lg/theory.h"

#include <array>
#include <optional>
#include <string_view>
#include <vector>

namespace lg {

enum class RouteId : std::uint8_t {
    pedal,
    pivot,
    backdoor,
    dominant,
    neapolitan,
    dim7,
    hexatonic,
    slam,
    // Same-key & live arrangement bridge archetypes (Wave 1 Bridge Studio)
    lift,
    strip,
    riser,
    gospel,
    halftime,
    solofill,
    // Dedicated Long-Bridge / Middle-8 narrative archetypes (4, 8, and 16 bars)
    middle8,
    breakdown,
    linecliche,
    epicmod,
    count
};

// Per-part transition behavior across the 4 quarters of a bridge.
enum class BridgeRoleMode : std::uint8_t { play, build, fill, drop };

using BridgeChoreo = std::array<std::array<BridgeRoleMode, 4>, 4>; // [role][quarter 0..3]

struct Route {
    RouteId id = RouteId::backdoor;
    std::string_view name;
    std::string_view why;
    int boldness = 1;          // 1 smooth .. 5 wild
    bool arrangement = false;  // true for same-key arrangement bridges, false for harmonic modulations
    bool defaultDropBreath = false;
    BridgeChoreo defaultChoreo{};
    std::vector<Chord> chords; // written in 8 beats; a bridge rescales them to its own length
};

std::string_view routeIdString(RouteId id) noexcept;
std::optional<RouteId> routeFromString(std::string_view s) noexcept;
std::string_view bridgeRoleModeString(BridgeRoleMode m) noexcept;
std::optional<BridgeRoleMode> bridgeRoleModeFromString(std::string_view s) noexcept;
bool routeIsArrangement(RouteId id) noexcept;

// Every family that applies to the pair. When `from == to` (or relative major/minor), arrangement bridges appear
// first; for distant key changes, harmonic modulation bridges appear first while arrangement bridges remain available.
std::vector<Route> routesFor(Key from, Key to);

// The requested route, or the first available one when the pair has no such family.
Route routeOrFirst(Key from, Key to, RouteId wanted);

// Length-aware multi-act chord progression for any bridge length (1, 2, 4, 8, or 16 bars).
// Short bridges (1-2 bars) scale the concise turnaround; 4/8/16-bar bridges generate full evolving progressions.
std::vector<Chord> routeChordsForLength(RouteId id, Key from, Key to, int bars);

} // namespace lg
