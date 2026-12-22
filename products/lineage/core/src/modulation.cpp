// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/modulators.h"

namespace ln {

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (kModSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

namespace {
ModRoute route(ModSource source, ParamId param, float amount) { return {source, *modDestFor(param), amount}; }
} // namespace

ModRoutes defaultRoutes() noexcept {
    using S = ModSource;
    using P = ParamId;
    const std::array<ModRoute, 27> list{{
        // Default modulators & MIDI expression
        route(S::mod1, P::filt1Hz, 0.36f),
        route(S::mod2, P::filt2Hz, 0.48f),
        route(S::mod3, P::tone, 0.35f),
        route(S::mod4, P::strataPos, 0.45f),
        route(S::wheel, P::filt2Hz, 0.55f),
        route(S::wheel, P::tone, 0.45f),
        route(S::pressure, P::drive, 0.42f),
        route(S::slide, P::filt1Hz, 0.72f),
        // Eight musical default macros (Macro 1..8)
        route(S::macro1, P::filt1Hz, 0.80f),
        route(S::macro1, P::outputGain, -0.20f),
        route(S::macro2, P::drive, 0.76f),
        route(S::macro2, P::asym, 0.46f),
        route(S::macro2, P::outputGain, -0.22f),
        route(S::macro3, P::tone, 0.74f),
        route(S::macro3, P::detune, 0.62f),
        route(S::macro4, P::filt2Hz, -0.92f),
        route(S::macro4, P::filt2Res, -0.80f),
        route(S::macro4, P::mod2Depth, -0.46f),
        route(S::macro5, P::mod1Depth, 0.52f),
        route(S::macro5, P::mod2Depth, 0.46f),
        route(S::macro6, P::disperse, 0.86f),
        route(S::macro6, P::density, 0.68f),
        route(S::macro6, P::postTone, -0.35f),
        route(S::macro7, P::subWarmth, 0.90f),
        route(S::macro7, P::subSplit, 0.60f),
        route(S::macro8, P::width, -0.72f),
        route(S::macro8, P::postTone, 0.52f),
    }};
    static_assert(std::tuple_size_v<decltype(list)> + 5 == kModSlotCount,
                  "the default routes leave 5 matrix slots free for user patching");
    ModRoutes routes{};
    std::copy(list.begin(), list.end(), routes.begin());
    return routes;
}

MacroNames defaultMacroNames() noexcept {
    return {"Filter", "Drive", "Tone", "Notch", "Motion", "Disperse", "Warmth", "Width"};
}

ModulationState modulationAt(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                             const LaneClock& clock, double velocity, int note) noexcept {
    ModulationState state;
    ModSourceValues sources = restingSources(params, velocity, note);
    for (int m = 0; m < kModCount; ++m) {
        const auto i = static_cast<std::size_t>(m);
        const double send = modSend(params, curves, m, clock);
        sources[static_cast<std::size_t>(modulatorSource(m))] = send;
        state.modValue[i] = static_cast<float>(send);
        state.modPhase[i] = static_cast<float>(modPhase(params, m, clock));
        state.modTime[i] = modTime(params, m);
        state.modClock[i] = state.modTime[i].tempo() ? clock.hostPpq : clock.freeSec;
    }
    for (std::size_t s = 0; s < sources.size(); ++s)
        state.source[s] = static_cast<float>(sources[s]);
    for (std::size_t r = 0; r < routes.size(); ++r)
        state.route[r] = static_cast<float>(routeSend(routes[r], sources));
    state.effective = modulated(params, routes, sources).values;
    return state;
}

} // namespace ln
