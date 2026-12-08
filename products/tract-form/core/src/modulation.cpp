// SPDX-License-Identifier: AGPL-3.0-or-later
#include "tf/modulation.h"

namespace tf {

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (kModSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

namespace {
ModRoute route(ModSource source, ParamId param, float amount) { return {source, *modDestFor(param), amount}; }
} // namespace

// Default Init ("Velvet Roller") routes: expressive Hero X/Y morphing, clean velocity & Wheel dynamics,
// gentle slow vocal breath, and eight musical macros (zero chaotic noise LFOs).
ModRoutes defaultRoutes() noexcept {
    using S = ModSource;
    using P = ParamId;
    const std::array<ModRoute, 38> list{{
        // Gentle slow breathing on the physical vocal tract.
        route(S::mod1, P::morphX, 0.36f),
        route(S::mod6, P::morphY, 0.14f),
        // Expressive Hero X/Y coupling: Pad Y smoothly opens filter + warmth; Pad X enriches vocal focus & shimmer.
        route(S::padY, P::cutoff, 0.36f),
        route(S::padY, P::drive, 0.28f),
        route(S::padY, P::chorus, 0.22f),
        route(S::padX, P::tractQ, 0.24f),
        route(S::padX, P::bShape, 0.26f),
        // Keyboard expression: velocity, Mod Wheel, Pressure, Slide.
        route(S::velocity, P::cutoff, 0.16f),
        route(S::velocity, P::drive, 0.18f),
        route(S::wheel, P::morphY, 0.55f),
        route(S::wheel, P::cutoff, 0.34f),
        route(S::wheel, P::beat, 0.42f),
        route(S::wheel, P::chorus, 0.35f),
        route(S::pressure, P::morphX, 0.45f),
        route(S::pressure, P::tractQ, 0.38f),
        route(S::slide, P::morphX, 0.65f),
        // Eight musical macros for Coupled Reese: Tone, Vocal, Pluck, Warmth, Sub, Motion, Space, Width.
        route(S::macro1, P::cutoff, 0.55f),
        route(S::macro1, P::air, 0.55f),
        route(S::macro2, P::tract, 0.85f),
        route(S::macro2, P::morphX, 0.65f),
        route(S::macro2, P::tractQ, 0.45f),
        route(S::macro3, P::fEnvDecay, -0.60f),
        route(S::macro3, P::fEnvCutoff, 0.55f),
        route(S::macro3, P::ampDecay, -0.45f),
        route(S::macro4, P::drive, 0.54f),
        route(S::macro4, P::warp, 0.65f),
        route(S::macro4, P::asym, 0.45f),
        route(S::macro4, P::filterDrive, 0.42f),
        route(S::macro4, P::growlLevel, -0.45f),
        route(S::macro5, P::subLevel, 0.85f),
        route(S::macro5, P::subWarmth, 0.80f),
        route(S::macro5, P::weight, 0.55f),
        route(S::macro5, P::cutoff, -0.22f),
        route(S::macro6, P::mod1Depth, 0.85f),
        route(S::macro6, P::beat, 0.72f),
        route(S::macro6, P::morphY, 0.32f),
        route(S::macro7, P::chorus, 0.80f),
        route(S::macro8, P::width, 0.65f),
    }};
    ModRoutes routes{};
    std::copy(list.begin(), list.end(), routes.begin());
    return routes;
}

MacroNames defaultMacroNames() noexcept {
    return {"Tone", "Vocal", "Pluck", "Warmth", "Sub", "Motion", "Space", "Width"};
}

} // namespace tf
