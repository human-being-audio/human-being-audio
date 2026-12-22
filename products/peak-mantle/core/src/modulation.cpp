// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cr/modulation.h"
#include "cr/modulators.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace cr {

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
    routes[0] = makeRoute(ModSource::macro1, ParamId::dispersion, 0.75f);  // Disperse
    routes[1] = makeRoute(ModSource::macro2, ParamId::ottDepth, 0.65f);    // Squeeze
    routes[2] = makeRoute(ModSource::macro3, ParamId::ottTilt, 0.70f);     // Tilt
    routes[3] = makeRoute(ModSource::macro4, ParamId::clipDrive, 0.55f);   // Drive
    routes[4] = makeRoute(ModSource::macro5, ParamId::clipKnee, 0.60f);    // Smooth
    routes[5] = makeRoute(ModSource::macro6, ParamId::chirpFocus, 0.45f);  // Focus
    routes[6] = makeRoute(ModSource::macro7, ParamId::limRelease, -0.45f); // Snap
    routes[7] = makeRoute(ModSource::macro8, ParamId::mix, -0.55f);        // Parallel
    return routes;
}

MacroNames defaultMacroNames() {
    return {"Disperse", "Squeeze", "Tilt", "Drive", "Smooth", "Focus", "Snap", "Parallel"};
}

ModCurves defaultModCurves() noexcept {
    ModCurves curves{};
    for (auto& c : curves)
        c = hba::dsp::curves::sine();
    return curves;
}

ModSourceValues restingSources(const Params& params) noexcept HBA_NONBLOCKING {
    ModSourceValues s{};
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(params[macroParam(k)]);
    return s;
}

ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept HBA_NONBLOCKING {
    ModSourceValues s = restingSources(params);
    for (const ModSource m : kHeldMidiSources)
        s[static_cast<std::size_t>(m)] = held[static_cast<std::size_t>(m)];
    return s;
}

} // namespace cr
