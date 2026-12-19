// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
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
    routes[0] = makeRoute(ModSource::wheel, ParamId::morph, 0.75f);
    routes[1] = makeRoute(ModSource::pressure, ParamId::swirl, 0.65f);
    routes[2] = makeRoute(ModSource::macro1, ParamId::tilt, -0.96f); // Darken
    routes[3] = makeRoute(ModSource::macro1, ParamId::outputGain, -0.22f);
    routes[4] = makeRoute(ModSource::macro2, ParamId::morph, 0.86f); // Morph
    routes[5] = makeRoute(ModSource::macro2, ParamId::width, 0.92f);
    routes[6] = makeRoute(ModSource::macro2, ParamId::tilt, 0.62f);
    routes[7] = makeRoute(ModSource::macro3, ParamId::nodeARate, 0.68f); // Chorus
    routes[8] = makeRoute(ModSource::macro3, ParamId::width, -0.88f);
    routes[9] = makeRoute(ModSource::macro3, ParamId::tilt, 0.78f);
    routes[10] = makeRoute(ModSource::macro4, ParamId::nodeDLevel, 0.72f); // Halo
    routes[11] = makeRoute(ModSource::macro4, ParamId::width, -0.95f);
    routes[12] = makeRoute(ModSource::macro4, ParamId::tilt, 0.95f);
    routes[13] = makeRoute(ModSource::macro4, ParamId::mix, 0.38f);
    routes[14] = makeRoute(ModSource::macro5, ParamId::swirl, 0.644f); // Swirl
    routes[15] = makeRoute(ModSource::macro5, ParamId::mix, 0.389f);
    routes[16] = makeRoute(ModSource::macro5, ParamId::tilt, 0.95f);
    routes[17] = makeRoute(ModSource::macro6, ParamId::fbSpiral, 0.44f); // Spiral
    routes[18] = makeRoute(ModSource::macro6, ParamId::tilt, 0.95f);
    routes[19] = makeRoute(ModSource::macro6, ParamId::width, -0.95f);
    routes[20] = makeRoute(ModSource::macro6, ParamId::mix, 0.346f);
    routes[21] = makeRoute(ModSource::macro7, ParamId::drive, 0.95f); // Drive
    routes[22] = makeRoute(ModSource::macro7, ParamId::tilt, 0.95f);
    routes[23] = makeRoute(ModSource::macro7, ParamId::width, -0.95f);
    routes[24] = makeRoute(ModSource::macro7, ParamId::mix, 0.389f);
    routes[25] = makeRoute(ModSource::macro8, ParamId::mix, 0.475f); // Space
    routes[26] = makeRoute(ModSource::macro8, ParamId::width, 0.799f);
    return routes;
}

MacroNames defaultMacroNames() { return {"Darken", "Morph", "Chorus", "Halo", "Swirl", "Spiral", "Drive", "Space"}; }

ModCurves defaultModCurves() noexcept {
    ModCurves curves{};
    for (auto& c : curves)
        c = hba::dsp::curves::sine();
    return curves;
}

ModSourceValues restingSources(const Params& params) noexcept HBA_NONBLOCKING {
    ModSourceValues s{};
    s[static_cast<std::size_t>(ModSource::morph)] = static_cast<double>(params[ParamId::morph]);
    s[static_cast<std::size_t>(ModSource::swirl)] = static_cast<double>(params[ParamId::swirl]);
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

} // namespace co
