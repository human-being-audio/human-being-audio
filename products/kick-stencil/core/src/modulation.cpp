// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dt/modulation.h"

#include "dt/modulators.h"

namespace dt {

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (kModSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

hba::dsp::MapCurve fullVelocityMap() noexcept {
    return hba::dsp::maps::make(
        {{0.0f, -1.0f, 0.0f, hba::dsp::Segment::line}, {1.0f, 0.0f, 0.0f, hba::dsp::Segment::line}});
}

ModRoute velocityRoute(ParamId dest, float amount) noexcept {
    ModRoute route;
    route.source = ModSource::velocity;
    route.dest = *modDestFor(dest);
    route.amount = amount;
    route.map = fullVelocityMap();
    return route;
}

ModRoutes defaultRoutes(float velToPunch) noexcept {
    ModRoutes routes{};
    std::size_t slot = 0;
    if (const float amount = forceAmountForVelToPunch(std::clamp(velToPunch, 0.0f, 1.0f)); amount != 0.0f)
        routes[slot++] = velocityRoute(ParamId::force, amount);
    routes[slot++] = velocityRoute(ParamId::beaterTone, kBeaterVelocityAmount);
    routes[slot++] = velocityRoute(ParamId::noiseHz, kNoiseVelocityAmount);
    return routes;
}

MacroNames defaultMacroNames() {
    MacroNames names;
    for (int k = 0; k < kMacroCount; ++k)
        names[static_cast<std::size_t>(k)] = "Macro " + std::to_string(k + 1);
    return names;
}

ModSourceValues restingSources(const Params& params, double velocity, int note, double env1, double env2) noexcept {
    ModSourceValues s{};
    s[static_cast<std::size_t>(ModSource::env1)] = env1;
    s[static_cast<std::size_t>(ModSource::env2)] = env2;
    s[static_cast<std::size_t>(ModSource::velocity)] = std::clamp(velocity, 0.0, 1.0);
    s[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(note);
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
    return s;
}

ModCurves defaultModCurves() noexcept {
    using hba::dsp::Segment;
    ModCurves curves;
    // Env 1: a decay from full to nothing, fast at first. Env 2: a short blip over its first quarter.
    curves[0] = hba::dsp::curves::make({{0.0f, 1.0f, -0.5f, Segment::line}, {0.9999f, 0.0f, 0.0f, Segment::line}});
    curves[1] = hba::dsp::curves::make({{0.0f, 1.0f, -0.6f, Segment::line}, {0.25f, 0.0f, 0.0f, Segment::line}});
    curves[2] = hba::dsp::curves::sine();
    return curves;
}

} // namespace dt
