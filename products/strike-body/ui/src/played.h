// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Every value as the engine plays it. While a hit sounds, what the engine reports (its routes and the performance
// moves Punch, Tight, Metal and Smack applied). At rest, the next hit as the routes and the performance moves will
// play it (restValues). Every picture draws from these and applies no performance of its own (the
// perf:: helpers are the identity with their performance argument at 0), so a move is never counted twice.
#pragma once

#include "theme.h"

#include "sb/modulation.h"
#include "sb/performance.h"

#include <array>
#include <cstddef>

namespace sb::ui {

// At rest: the next hit as the anatomy renders it (Main at full velocity, sb/anatomy_render.h). The routes move
// the set values with the macros where they are and Velocity at 1 (envelopes, the LFO, Note and Random at the
// hit's start: 0); then the performance moves, read from the routed values, as the engine applies them.
inline std::array<float, kParamCount> restValues(const Context& ctx) {
    Params set = Params::defaults();
    for (std::size_t i = 0; i < set.values.size(); ++i)
        set.values[i] = ctx.model.get(static_cast<ParamId>(i));
    ModRoutes routes{};
    for (std::size_t slot = 0; slot < routes.size(); ++slot)
        routes[slot] = ctx.model.modRoute(static_cast<int>(slot));
    ModSourceValues sources = restingSources(set);
    sources[static_cast<std::size_t>(ModSource::velocity)] = 1.0;
    auto v = modulated(set, routes, sources).values;
    const auto of = [&v](ParamId id) { return static_cast<double>(v[static_cast<std::size_t>(id)]); };
    applyPerformance(v, Performance{of(ParamId::punch), of(ParamId::tight), of(ParamId::metal), of(ParamId::smack)});
    return v;
}

inline std::array<float, kParamCount> playedValues(Context& ctx) {
    if (!ctx.model.sounding())
        return restValues(ctx);
    std::array<float, kParamCount> v{};
    for (std::size_t i = 0; i < v.size(); ++i)
        v[i] = ctx.model.effective(static_cast<ParamId>(i));
    return v;
}

inline Params playedParams(Context& ctx) {
    Params p = Params::defaults();
    p.values = playedValues(ctx);
    return p;
}

// How a played value relates to its stored one (what Tight or Punch does to a time), so a handle placed at the
// played value can store the value that plays where the pointer is.
inline float playedRatio(const Context& ctx, ParamId id) {
    const float set = ctx.model.get(id);
    const float played = restValues(ctx)[static_cast<std::size_t>(id)];
    return set > 0.0f && played > 0.0f ? played / set : 1.0f;
}
// ... and the offset, for values the moves add to (a drop in semitones, a tune, an amount).
inline float playedOffset(const Context& ctx, ParamId id) {
    return restValues(ctx)[static_cast<std::size_t>(id)] - ctx.model.get(id);
}

} // namespace sb::ui
