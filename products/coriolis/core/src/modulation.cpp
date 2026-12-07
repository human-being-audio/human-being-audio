// SPDX-License-Identifier: AGPL-3.0-or-later
#include "co/modulation.h"
#include "co/modulators.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace co {

std::optional<ModSource> findModSource(std::string_view name) {
    std::string needle;
    needle.reserve(name.size());
    for (const char c : name)
        needle.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    for (std::size_t i = 0; i < kModSources.size(); ++i) {
        std::string cand;
        cand.reserve(kModSources[i].name.size());
        for (const char c : kModSources[i].name)
            cand.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        if (cand == needle)
            return static_cast<ModSource>(i);
    }
    return std::nullopt;
}

ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map, ModSource via) noexcept {
    const auto dest = modDestFor(param);
    if (!dest)
        return {};
    ModRoute r{};
    r.source = source;
    r.dest = *dest;
    r.amount = std::clamp(amount, -1.0f, 1.0f);
    r.map = map;
    r.via = via;
    return r;
}

ModRoutes defaultRoutes() noexcept {
    ModRoutes routes{};
    routes[0] = makeRoute(ModSource::wheel, ParamId::morph, 0.70f);
    routes[1] = makeRoute(ModSource::pressure, ParamId::swirl, 0.65f);
    routes[2] = makeRoute(ModSource::macro1, ParamId::morph, 0.75f);         // Morph
    routes[3] = makeRoute(ModSource::macro2, ParamId::swirl, 0.65f);         // Swirl
    routes[4] = makeRoute(ModSource::macro3, ParamId::fbSpiral, 0.42f);      // Spiral
    routes[5] = makeRoute(ModSource::macro4, ParamId::nodeAFeedback, 0.65f); // Phase
    routes[6] = makeRoute(ModSource::macro5, ParamId::nodeBDepth, 0.55f);    // Orbit
    routes[7] = makeRoute(ModSource::macro6, ParamId::tilt, 0.45f);          // Tone
    routes[8] = makeRoute(ModSource::macro7, ParamId::drive, 0.65f);         // Drive
    routes[9] = makeRoute(ModSource::macro8, ParamId::mix, 0.45f);           // Space
    return routes;
}

MacroNames defaultMacroNames() { return {"Morph", "Swirl", "Spiral", "Phase", "Orbit", "Tone", "Drive", "Space"}; }

ModCurves defaultModCurves() noexcept {
    ModCurves curves{};
    for (auto& c : curves)
        c = hba::dsp::curves::sine();
    return curves;
}

ModSourceValues restingSources(const Params& params) noexcept CO_NONBLOCKING {
    ModSourceValues s{};
    s[static_cast<std::size_t>(ModSource::morph)] = static_cast<double>(params[ParamId::morph]);
    s[static_cast<std::size_t>(ModSource::swirl)] = static_cast<double>(params[ParamId::swirl]);
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(params[macroParam(k)]);
    return s;
}

ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept CO_NONBLOCKING {
    ModSourceValues s = restingSources(params);
    for (const ModSource m : kHeldMidiSources)
        s[static_cast<std::size_t>(m)] = held[static_cast<std::size_t>(m)];
    return s;
}

} // namespace co
