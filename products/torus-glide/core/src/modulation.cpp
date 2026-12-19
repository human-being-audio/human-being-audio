// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tg/modulation.h"

#include "tg/modulators.h"

namespace tg {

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
    const std::array<ModRoute, 15> list{{
        makeRoute(S::mod1, P::morph, 1.0f, unipolarMap()),
        makeRoute(S::mod2, P::filterHz, 0.30f),
        makeRoute(S::wheel, P::morph, kWheelMorphAmount),
        makeRoute(S::slide, P::filterHz, kSlideFilterAmount),
        makeRoute(S::pressure, P::drive, kPressureDriveAmount),
        makeRoute(S::macro1, P::filterHz, 0.50f),
        makeRoute(S::macro2, P::bellCenter, 0.60f),
        makeRoute(S::macro3, P::drive, 0.80f),
        makeRoute(S::macro3, P::outputDb, -0.12f),
        makeRoute(S::macro4, P::morph, 0.80f),
        makeRoute(S::macro5, P::gravity, 0.90f),
        makeRoute(S::macro6, P::rissetGate, 0.90f),
        makeRoute(S::macro7, P::subWarmth, 0.90f),
        makeRoute(S::macro7, P::subAnchor, 0.40f),
        makeRoute(S::macro8, P::space, 0.90f),
    }};
    ModRoutes routes{};
    std::copy(list.begin(), list.end(), routes.begin());
    return routes;
}

MacroNames defaultMacroNames() { return {"Bright", "Bell", "Drive", "Morph", "Gravity", "Gate", "Weight", "Space"}; }

ModSourceValues restingSources(const Params& params, double velocity, int note) noexcept {
    ModSourceValues s{};
    s[static_cast<std::size_t>(ModSource::velocity)] = std::clamp(velocity, 0.0, 1.0);
    s[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(static_cast<double>(note));
    s[static_cast<std::size_t>(ModSource::padX)] = std::clamp(static_cast<double>(params[ParamId::padX]), 0.0, 1.0);
    s[static_cast<std::size_t>(ModSource::padY)] = std::clamp(static_cast<double>(params[ParamId::padY]), 0.0, 1.0);
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
    return s;
}

hba::dsp::Curve rampUpCurve() noexcept {
    using hba::dsp::Segment;
    return hba::dsp::curves::make({{0.0f, -1.0f, 0.0f, Segment::line}, {0.995f, 1.0f, 0.0f, Segment::hold}});
}

hba::dsp::Curve triangleCurve() noexcept {
    using hba::dsp::Segment;
    return hba::dsp::curves::make({{0.0f, -1.0f, 0.0f, Segment::smooth}, {0.5f, 1.0f, 0.0f, Segment::smooth}});
}

ModCurves defaultModCurves() noexcept {
    return {rampUpCurve(), triangleCurve(), hba::dsp::curves::sine(), hba::dsp::curves::sine()};
}

} // namespace tg
