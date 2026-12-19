// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pf/modulation.h"

#include "pf/modulators.h"

namespace pf {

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

ModRoutes defaultRoutes() noexcept {
    using S = ModSource;
    using P = ParamId;
    const std::array<ModRoute, 16> list{{
        makeRoute(S::mod1, P::morphX, 0.42f),
        makeRoute(S::mod2, P::morphY, 0.34f),
        makeRoute(S::wheel, P::morphY, kWheelMorphYAmount),
        makeRoute(S::slide, P::morphX, kSlideMorphXAmount),
        makeRoute(S::pressure, P::morphZ, kPressureMorphZAmount),
        makeRoute(S::pressure, P::drive, kPressureDriveAmount),
        makeRoute(S::bend, P::freq, kBendFreqAmount),
        makeRoute(S::macro1, P::morphX, 0.8f),
        makeRoute(S::macro2, P::morphY, 0.8f),
        makeRoute(S::macro3, P::morphZ, 0.8f),
        makeRoute(S::macro4, P::freq, 0.125f),
        makeRoute(S::macro5, P::res, 0.6f),
        makeRoute(S::macro6, P::drive, 0.8f),
        makeRoute(S::macro6, P::outputGain, -0.08f),
        makeRoute(S::macro7, P::motion, 0.8f),
        makeRoute(S::macro8, P::spread, 0.9f),
    }};
    ModRoutes routes{};
    std::copy(list.begin(), list.end(), routes.begin());
    return routes;
}

MacroNames defaultMacroNames() { return {"Vowel", "Throat", "Depth", "Pitch", "Reso", "Drive", "Motion", "Spread"}; }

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

} // namespace pf
