// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "xd/modulation.h"

#include "xd/modulators.h"

namespace xd {

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (kModSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map, ModSource via) noexcept {
    return Matrix::route(source, param, amount, map, via);
}

ModRoutes defaultRoutes() noexcept {
    using S = ModSource;
    using P = ParamId;
    ModRoutes routes{};
    routes[0] = makeRoute(S::mod1, P::lowHigh, 0.45f);
    routes[1] = makeRoute(S::wheel, P::fold, 0.55f);
    routes[2] = makeRoute(S::pressure, P::drive, 0.3f);
    routes[3] = makeRoute(S::slide, P::highSplit, 0.125f);
    routes[4] = makeRoute(S::bend, P::lowSplit, 1.0f);
    routes[5] = makeRoute(S::bend, P::highSplit, 1.0f);
    routes[6] = makeRoute(S::macro1, P::highFeed, 0.55f);
    routes[7] = makeRoute(S::macro2, P::lowMid, 0.85f);
    routes[8] = makeRoute(S::macro2, P::midOut, -0.46f);
    routes[9] = makeRoute(S::macro3, P::drive, 0.55f);
    routes[10] = makeRoute(S::macro4, P::bias, 0.78f);
    routes[11] = makeRoute(S::macro4, P::drive, 0.41f);
    routes[12] = makeRoute(S::macro5, P::fold, 0.8f);
    routes[13] = makeRoute(S::macro6, P::lowSplit, 0.18f);
    routes[14] = makeRoute(S::macro6, P::lowOut, 0.55f);
    routes[15] = makeRoute(S::macro6, P::outputGain, -0.32f);
    routes[16] = makeRoute(S::macro7, P::midFeed, 0.42f);
    routes[17] = makeRoute(S::macro8, P::spread, 1.0f);
    routes[18] = makeRoute(S::macro8, P::highFeed, 0.55f);
    routes[19] = makeRoute(S::macro8, P::lowHigh, -0.47f);
    return routes;
}

MacroNames defaultMacroNames() { return {"Chrome", "Glue", "Fury", "Even", "Fray", "Chest", "Bark", "Spread"}; }

ModSourceValues restingSources(const Params& params) noexcept {
    ModSourceValues s{};
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
    return s;
}

ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept {
    ModSourceValues s = restingSources(params);
    for (const ModSource source : kHeldMidiSources)
        s[static_cast<std::size_t>(source)] = held[static_cast<std::size_t>(source)];
    return s;
}

ModCurves defaultModCurves() noexcept {
    ModCurves curves;
    curves.fill(hba::dsp::curves::sine());
    return curves;
}

} // namespace xd
