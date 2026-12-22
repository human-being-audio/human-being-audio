// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ap/modulation.h"
#include "ap/modulators.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace ap {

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
    // Expressive default performance routing: wheel swells shape toward reverse suction,
    // aftertouch blooms shimmer, and eight useful macros on Init.
    routes[0] = makeRoute(ModSource::wheel, ParamId::shape, 0.50f);
    routes[1] = makeRoute(ModSource::pressure, ParamId::shimmer, 0.45f);
    routes[2] = makeRoute(ModSource::macro1, ParamId::shape, 0.50f);    // Suction
    routes[3] = makeRoute(ModSource::macro2, ParamId::size, 0.40f);     // Chamber
    routes[4] = makeRoute(ModSource::macro3, ParamId::shimmer, 0.65f);  // Shimmer
    routes[5] = makeRoute(ModSource::macro4, ParamId::darkness, 0.55f); // Darken
    routes[6] = makeRoute(ModSource::macro5, ParamId::decay, 0.45f);    // Tail
    routes[7] = makeRoute(ModSource::macro6, ParamId::drive, 0.60f);    // Bloom
    routes[8] = makeRoute(ModSource::macro7, ParamId::duck, 0.75f);     // Duck
    routes[9] = makeRoute(ModSource::macro8, ParamId::mix, 0.45f);      // Space
    return routes;
}

MacroNames defaultMacroNames() { return {"Suction", "Chamber", "Shimmer", "Darken", "Tail", "Bloom", "Duck", "Space"}; }

ModCurves defaultModCurves() noexcept {
    ModCurves curves{};
    for (auto& c : curves)
        c = hba::dsp::curves::sine();
    return curves;
}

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

} // namespace ap
