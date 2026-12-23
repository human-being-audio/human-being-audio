// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "st/modulation.h"

#include "st/modulators.h"

namespace st {

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (kModSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map, ModSource via) noexcept {
    return Matrix::route(source, param, amount, map, via);
}

// What a new Stage plays: the sound on the first four controls, a slow swell on the fifth, and hands on the rest.
ModRoutes defaultRoutes() noexcept {
    using S = ModSource;
    ModRoutes routes{};
    const auto knob = [](int k) { return knobParam(k - 1); };
    routes[0] = makeRoute(S::low, knob(1), 0.5f);
    routes[1] = makeRoute(S::onset, knob(2), 0.5f);
    routes[2] = makeRoute(S::bright, knob(3), 0.4f);
    routes[3] = makeRoute(S::high, knob(4), 0.45f);
    routes[4] = makeRoute(S::mod1, knob(5), 0.3f);
    routes[5] = makeRoute(S::wheel, knob(6), 0.5f);
    routes[6] = makeRoute(S::pressure, knob(7), 0.5f);
    routes[7] = makeRoute(S::key, knob(8), 0.5f);
    routes[8] = makeRoute(S::macro1, knob(1), 0.45f);
    routes[9] = makeRoute(S::macro2, knob(2), 0.45f);
    routes[10] = makeRoute(S::macro3, knob(3), 0.45f);
    routes[11] = makeRoute(S::macro4, knob(4), 0.45f);
    routes[12] = makeRoute(S::macro5, knob(5), 0.45f);
    routes[13] = makeRoute(S::macro6, ParamId::sens, 0.5f);
    routes[14] = makeRoute(S::macro7, ParamId::fall, 0.7f);
    routes[15] = makeRoute(S::macro8, knob(5), -0.45f);
    routes[16] = makeRoute(S::macro8, knob(1), -0.45f);
    return routes;
}

MacroNames defaultMacroNames() { return {"Weight", "Impact", "Colour", "Sparkle", "Drift", "Reach", "Linger", "Hush"}; }

ModSourceValues restingSources(const Params& params) noexcept {
    ModSourceValues s{};
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
    return s;
}

ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept {
    ModSourceValues s = restingSources(params);
    for (const ModSource source : kHeldSources)
        s[static_cast<std::size_t>(source)] = held[static_cast<std::size_t>(source)];
    return s;
}

ModCurves defaultModCurves() noexcept {
    ModCurves curves;
    curves.fill(hba::dsp::curves::sine());
    return curves;
}

} // namespace st
