// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cn/modulation.h"

namespace cn {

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
    const std::array<ModRoute, 22> list{{
        route(S::mod1, P::morph, 0.24f),
        route(S::mod2, P::corpusX, 0.30f),
        route(S::centroid, P::filterHz, 0.22f),
        route(S::flux, P::stereoDecor, 0.35f),
        route(S::macro1, P::morph, 0.72f),
        route(S::macro1, P::otSharpness, 0.32f),
        route(S::macro2, P::transportShift, 0.50f),
        route(S::macro2, P::phaseCoherence, -0.25f),
        route(S::macro3, P::corpusX, 0.65f),
        route(S::macro3, P::corpusY, 0.45f),
        route(S::macro4, P::phaseCoherence, -0.68f),
        route(S::macro4, P::feedback, 0.52f),
        route(S::macro5, P::filterHz, -0.78f),
        route(S::macro5, P::filterRes, 0.48f),
        route(S::macro6, P::transientBypass, -0.65f),
        route(S::macro6, P::otFormant, 0.60f),
        route(S::macro7, P::toneTilt, 0.58f),
        route(S::macro7, P::subSplit, 0.35f),
        route(S::macro8, P::width, 0.65f),
        route(S::macro8, P::stereoDecor, 0.55f),
        route(S::macro8, P::feedback, 0.30f),
        route(S::macro8, P::outputGain, -0.08f),
    }};
    static_assert(std::tuple_size_v<decltype(list)> + 10 <= kModSlotCount,
                  "Default routes leave 10 matrix slots free for the player's own patching");
    ModRoutes routes{};
    std::copy(list.begin(), list.end(), routes.begin());
    return routes;
}

MacroNames defaultMacroNames() noexcept {
    return {"Morph", "Glide", "Corpus", "Cloud", "Filter", "Formant", "Tilt", "Space"};
}

} // namespace cn
