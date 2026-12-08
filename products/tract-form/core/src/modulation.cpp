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

ModRoutes defaultRoutes() noexcept {
    using S = ModSource;
    using P = ParamId;
    // Velocity routes: full velocity adds 1.5 x 0.35 octave of Reach and 0.25 x 0.35 of
    // Drive, so Reach and Drive sit that much lower for a velocity-0 note.
    constexpr float kVelSens = 0.35f;
    const std::array<ModRoute, 36> list{{
        route(S::mod1, P::aPhase, 1.0f),
        route(S::mod1, P::bPhase, -1.0f),
        route(S::mod2, P::morph, 1.0f),
        route(S::mod3, P::drive, 1.0f),
        route(S::mod4, P::beat, 1.0f),
        route(S::velocity, P::reach, 0.75f * kVelSens),
        route(S::velocity, P::drive, 0.5f * kVelSens),
        route(S::wheel, P::drive, 0.7f),
        route(S::wheel, P::beat, 0.55f),
        route(S::wheel, P::reeseCross, 0.40f),
        route(S::wheel, P::air, 0.40f),
        route(S::pressure, P::coupling, 0.7f),
        route(S::pressure, P::sculpt, 0.5f),
        route(S::pressure, P::sculptRes, 0.6f),
        route(S::slide, P::morph, 1.0f),
        route(S::macro1, P::reach, 0.45f),
        route(S::macro1, P::air, 0.85f),
        route(S::macro1, P::weight, -0.55f),
        route(S::macro1, P::aShape, 0.55f),
        route(S::macro1, P::bShape, 0.55f),
        route(S::macro2, P::drive, 0.8f),
        route(S::macro3, P::morph, -0.8f),
        route(S::macro3, P::tractShift, 0.3333f),
        route(S::macro4, P::mod1Depth, 0.5f),
        route(S::macro4, P::mod2Depth, 0.5f),
        route(S::macro5, P::coupling, 0.6f),
        route(S::macro6, P::sculpt, -0.82f),
        route(S::macro6, P::sculptDepth, 0.90f),
        route(S::macro6, P::sculptRes, 0.48f),
        route(S::macro6, P::sculptSpread, -0.60f),
        route(S::macro6, P::reach, -0.85f),
        route(S::macro7, P::subLevel, 0.6f),
        route(S::macro7, P::subWarmth, 0.8f),
        route(S::macro8, P::width, 0.36f),
        route(S::macro8, P::sideGain, 0.62f),
        route(S::macro8, P::xover, -0.55f),
    }};
    ModRoutes routes{};
    std::copy(list.begin(), list.end(), routes.begin());
    return routes;
}

MacroNames defaultMacroNames() noexcept {
    return {"Reach", "Growl", "Talk", "Motion", "Coupling", "Sculpt", "Sub", "Width"};
}

} // namespace tf
