// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/modulation.h"

#include "tl/modulators.h"

namespace tl {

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
        makeRoute(S::macro1, P::timeDepth, -0.82f),    makeRoute(S::macro2, P::gateDepth, 0.88f),
        makeRoute(S::macro3, P::stereoSlip, 0.82f),    makeRoute(S::macro4, P::platterInertia, 0.72f),
        makeRoute(S::macro5, P::tilt, -0.68f),         makeRoute(S::macro5, P::outputGain, -0.17f),
        makeRoute(S::macro6, P::drive, 0.82f),         makeRoute(S::macro6, P::outputGain, -0.04f),
        makeRoute(S::macro7, P::transientKeep, 0.85f), makeRoute(S::macro8, P::mix, -0.72f),
        makeRoute(S::macro8, P::outputGain, -0.10f),   makeRoute(S::wheel, P::scrubOffset, 0.6f),
        makeRoute(S::pressure, P::filterRes, 0.4f),    makeRoute(S::platter, P::filterCutoff, 0.25f),
    };
}

MacroNames defaultMacroNames() { return {"Warp", "Gate", "Slip", "Inertia", "Tone", "Grit", "Punch", "Blend"}; }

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
    for (auto& c : curves)
        c = hba::dsp::curves::sine();
    return curves;
}

} // namespace tl
