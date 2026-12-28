// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "wk/modulation.h"

#include "wk/modulators.h"

namespace wk {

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
    return {
        makeRoute(S::macro1, P::crash, 0.75f),      makeRoute(S::macro2, P::tension, 0.70f),
        makeRoute(S::macro3, P::stiffness, 0.75f),  makeRoute(S::macro4, P::clampPos, -0.75f),
        makeRoute(S::macro4, P::clampStiff, 0.85f), makeRoute(S::macro5, P::machWake, 0.75f),
        makeRoute(S::macro5, P::bow, 0.55f),        makeRoute(S::macro6, P::decay, 0.65f),
        makeRoute(S::macro7, P::orbitRate, 0.65f),  makeRoute(S::macro8, P::mix, -0.85f),
        makeRoute(S::wheel, P::clampPos, -0.60f),   makeRoute(S::pressure, P::crash, 0.60f),
        makeRoute(S::slide, P::tension, 0.40f),
    };
}

MacroNames defaultMacroNames() { return {"Crash", "Tension", "Bronze", "Vice", "Mach", "Ring", "Orbit", "Dry"}; }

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

} // namespace wk
