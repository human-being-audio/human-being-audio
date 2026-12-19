// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The values the drums play with, as every picture resolves them: the engine's while the transport runs (the Density
// pad included), the set values with the routes applied while it is stopped (the same function the engine reads).
#pragma once

#include "theme.h"

#include <algorithm>
#include <cstddef>

namespace cl::ui {

struct Playing {
    float density = 0.5f, dynamics = 0.5f, velocity = 1.0f, swing = 0.0f;
    float shiftMs = 0.0f; // Shift as played: the whole pattern, later (or earlier) against the host
    double rate = 1.0;
};

inline Playing playingValues(const Context& ctx) {
    const auto& v = ctx.model.visuals();
    Playing p;
    if (v.playing) {
        p.density = v.position.density;
        p.dynamics = v.position.dynamics;
        p.velocity = v.position.velocity;
        p.swing = v.position.swing;
        p.rate = static_cast<double>(v.position.rate);
        p.shiftMs = v.played[static_cast<std::size_t>(ParamId::shiftMs)];
        return p;
    }
    const Params played = ctx.model.playedParams();
    p.density = played[ParamId::density];
    p.dynamics = played[ParamId::dynamics];
    p.velocity = played[ParamId::velocity];
    p.swing = played[ParamId::swing];
    p.shiftMs = played[ParamId::shiftMs];
    p.rate = kSeqRateMultipliers[static_cast<std::size_t>(std::clamp(played.choice(ParamId::seqRate), 0, 2))];
    return p;
}

} // namespace cl::ui
