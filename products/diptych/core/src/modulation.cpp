// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dp/modulation.h"

#include "dp/modulators.h"

namespace dp {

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
    const std::array<ModRoute, 18> list{{
        makeRoute(S::mod1, P::f1Cutoff, kSweepAmount),
        makeRoute(S::wheel, P::f1Cutoff, kWheelCutoffAmount),
        makeRoute(S::pressure, P::f1Res, kPressureResAmount),
        makeRoute(S::slide, P::f2Cutoff, kSlideCutoffAmount),
        makeRoute(S::bend, P::f1Cutoff, kBendCutoffAmount),
        makeRoute(S::bend, P::f2Cutoff, kBendCutoffAmount),
        makeRoute(S::macro1, P::f1Cutoff, 0.375f),
        makeRoute(S::macro2, P::f1Res, 0.45f),
        makeRoute(S::macro3, P::f1Drive, 0.8f),
        makeRoute(S::macro4, P::f2Cutoff, 0.3f),
        makeRoute(S::macro5, P::f2Res, 0.45f),
        makeRoute(S::macro6, P::balance, 1.0f),
        makeRoute(S::macro7, P::motion, 0.9f),
        makeRoute(S::macro8, P::mix, -1.0f),
        // Level trims, fitted with the macro audit: no macro moves the level by more than 3 dB.
        makeRoute(S::macro1, P::outputGain, -0.1f),
        makeRoute(S::macro2, P::outputGain, -0.25f),
        makeRoute(S::macro5, P::outputGain, -0.25f),
        makeRoute(S::macro8, P::outputGain, -0.35f),
    }};
    ModRoutes routes{};
    std::copy(list.begin(), list.end(), routes.begin());
    return routes;
}

MacroNames defaultMacroNames() { return {"Open", "Reso", "Drive", "Second", "Edge", "Balance", "Motion", "Dry"}; }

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

} // namespace dp
