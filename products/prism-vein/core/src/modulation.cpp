// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pv/modulation.h"

#include "pv/modulators.h"

#include <hba/dsp/lane_math.h>

namespace pv {

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (kModSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map) noexcept {
    ModRoute route;
    route.source = source;
    route.dest = modDestFor(param).value_or(ModDest{});
    route.amount = amount;
    route.map = map;
    return route;
}

hba::dsp::MapCurve unipolarMap() noexcept {
    using hba::dsp::Segment;
    return hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, Segment::line}, {1.0f, 1.0f, 0.0f, Segment::line}});
}

ModRoutes defaultRoutes() noexcept {
    using S = ModSource;
    using P = ParamId;
    using hba::dsp::Segment;
    // Grit opens over the first half and keeps going; Shift steps through intervals a chord stays in tune at (a
    // minor third, a fourth, a fifth from 45% to 80%, an octave).
    const auto early = hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, Segment::smooth},
                                             {0.45f, 0.64f, 0.0f, Segment::smooth},
                                             {1.0f, 1.0f, 0.0f, Segment::line}});
    const auto steps = hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, Segment::hold},
                                             {0.15f, 0.25f, 0.0f, Segment::hold},
                                             {0.3f, 0.4167f, 0.0f, Segment::hold},
                                             {0.45f, 0.5833f, 0.0f, Segment::hold},
                                             {0.8f, 1.0f, 0.0f, Segment::hold}});
    const std::array<ModRoute, 27> list{{
        makeRoute(S::mod1, P::color, 0.12f),         makeRoute(S::wheel, P::talk, 1.0f),
        makeRoute(S::pressure, P::spin, 0.6f),       makeRoute(S::macro1, P::tilt, 1.0f),
        makeRoute(S::macro1, P::damp, -0.4f),        makeRoute(S::macro2, P::decay, 1.0f),
        makeRoute(S::macro2, P::damp, -1.0f),        makeRoute(S::macro2, P::color, 0.3f),
        makeRoute(S::macro3, P::stretch, 1.0f),      makeRoute(S::macro3, P::detune, 1.0f),
        makeRoute(S::macro3, P::color, 0.3f),        makeRoute(S::macro4, P::drive, 1.0f),
        makeRoute(S::macro4, P::grit, 1.0f, early),  makeRoute(S::macro4, P::tilt, 0.3f),
        makeRoute(S::macro4, P::outputDb, -0.08f),   makeRoute(S::macro5, P::shield, 1.0f),
        makeRoute(S::macro5, P::shieldSens, 1.0f),   makeRoute(S::macro5, P::outputDb, -0.06f),
        makeRoute(S::macro6, P::spin, 1.0f),         makeRoute(S::macro6, P::spinRate, 1.0f),
        makeRoute(S::macro6, P::detune, 1.0f),       makeRoute(S::macro6, P::color, 0.3f),
        makeRoute(S::macro7, P::shift, 1.0f, steps), makeRoute(S::macro8, P::width, 1.0f),
        makeRoute(S::macro8, P::spin, 1.0f),         makeRoute(S::macro8, P::decay, 1.0f),
        makeRoute(S::macro8, P::color, 0.3f),
    }};
    ModRoutes routes{};
    std::copy(list.begin(), list.end(), routes.begin());
    return routes;
}

MacroNames defaultMacroNames() { return {"Bright", "Ring", "Stretch", "Growl", "Punch", "Spin", "Shift", "Width"}; }

ModSourceValues restingSources(const Params& params, int rootNote) noexcept {
    ModSourceValues s{};
    s[static_cast<std::size_t>(ModSource::key)] = keySourceValue(static_cast<double>(rootNote));
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
    return s;
}

double chordRandomLevel(std::uint32_t count) noexcept PV_NONBLOCKING {
    return static_cast<double>(hba::dsp::laneHash(count * 0x9e3779b9U + 0x5f3759dfU)) / 2147483647.5 - 1.0;
}

ModCurves defaultModCurves() noexcept {
    return {hba::dsp::curves::sine(), hba::dsp::curves::triangle(), hba::dsp::curves::rampUp(),
            hba::dsp::curves::rampDown()};
}

} // namespace pv
