// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rm/modulation.h"
#include "rm/modulators.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace rm {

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
    routes[0] = makeRoute(ModSource::wheel, ParamId::feedback, 0.45f);
    routes[1] = makeRoute(ModSource::pressure, ParamId::drive, 0.50f);
    routes[2] = makeRoute(ModSource::macro1, ParamId::drive, 0.60f);      // Oxide
    routes[3] = makeRoute(ModSource::macro2, ParamId::feedback, 0.55f);   // Dub
    routes[4] = makeRoute(ModSource::macro3, ParamId::dubCutoff, -0.50f); // Darken
    routes[5] = makeRoute(ModSource::macro4, ParamId::wow, 0.65f);        // Drift
    routes[6] = makeRoute(ModSource::macro5, ParamId::wear, 0.65f);       // Wear
    routes[7] = makeRoute(ModSource::macro6, ParamId::headBump, 0.55f);   // Bump
    routes[8] = makeRoute(ModSource::macro7, ParamId::duck, 0.70f);       // Duck
    routes[9] = makeRoute(ModSource::macro8, ParamId::mix, 0.50f);        // Echo
    return routes;
}

MacroNames defaultMacroNames() { return {"Oxide", "Dub", "Darken", "Drift", "Wear", "Bump", "Duck", "Echo"}; }

ModSourceValues restingSources(const Params& params) noexcept {
    ModSourceValues s{};
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(params[macroParam(k)]);
    return s;
}

ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept {
    ModSourceValues s = restingSources(params);
    for (const ModSource m : kHeldMidiSources)
        s[static_cast<std::size_t>(m)] = held[static_cast<std::size_t>(m)];
    return s;
}

} // namespace rm
