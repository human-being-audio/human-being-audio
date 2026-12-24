// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sk/modulation.h"

#include "sk/modulators.h"

namespace sk {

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
        makeRoute(S::macro1, P::phaseScale, -0.667f), makeRoute(S::macro2, P::shear, 0.85f),
        makeRoute(S::macro3, P::snap, 0.85f),         makeRoute(S::macro4, P::unfold, 0.85f),
        makeRoute(S::macro5, P::bounce, 0.8f),        makeRoute(S::macro6, P::stereoSpread, 0.75f),
        makeRoute(S::macro7, P::tilt, -0.85f),        makeRoute(S::macro7, P::shear, -0.34f),
        makeRoute(S::macro8, P::scrub, 0.65f),        makeRoute(S::wheel, P::shear, 0.5f),
        makeRoute(S::pressure, P::tilt, 0.5f),        makeRoute(S::slide, P::subPivot, 0.25f),
    };
}

MacroNames defaultMacroNames() { return {"Mirror", "Shear", "Grid", "Unfold", "Bounce", "Spread", "Shade", "Slide"}; }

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

} // namespace sk
