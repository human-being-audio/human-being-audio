// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rc/modulation.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace rc {

namespace {
std::string normaliseName(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text)
        if (!std::isspace(static_cast<unsigned char>(c)) && c != '_' && c != '-')
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}
} // namespace

std::optional<ModSource> findModSource(std::string_view name) {
    const std::string want = normaliseName(name);
    if (want.empty())
        return std::nullopt;
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (normaliseName(kModSources[i].name) == want)
            return static_cast<ModSource>(i);
    if (want == "at" || want == "aftertouch")
        return ModSource::pressure;
    if (want == "modwheel" || want == "mw")
        return ModSource::wheel;
    if (want == "fus")
        return ModSource::fusion;
    return std::nullopt;
}

ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map, ModSource via) noexcept {
    ModRoute route{};
    if (const auto dest = modDestFor(param)) {
        route.source = source;
        route.dest = *dest;
        route.amount = std::clamp(amount, -1.0f, 1.0f);
        route.via = via;
        route.map = map;
    }
    return route;
}

ModRoutes defaultRoutes() noexcept {
    ModRoutes routes{};
    // Eight expressive default macros on Init: Sweep, Bend, Fusion, Sub, Drive, Width, Grain, Space.
    routes[0] = makeRoute(ModSource::macro1, ParamId::filterCutoff, 0.45f);
    routes[1] = makeRoute(ModSource::macro2, ParamId::curve, 0.65f);
    routes[2] = makeRoute(ModSource::macro3, ParamId::fusionDrive, 0.42f);
    routes[3] = makeRoute(ModSource::macro4, ParamId::subLevel, 0.42f);
    routes[4] = makeRoute(ModSource::macro5, ParamId::satDrive, 0.55f);
    routes[5] = makeRoute(ModSource::macro6, ParamId::stereoWidth, 0.45f);
    routes[6] = makeRoute(ModSource::macro7, ParamId::grainPitch, 0.50f);
    routes[7] = makeRoute(ModSource::macro8, ParamId::spaceMix, 0.52f);
    return routes;
}

MacroNames defaultMacroNames() { return {"Sweep", "Bend", "Fusion", "Sub", "Drive", "Width", "Grain", "Space"}; }

ModSourceValues restingSources(const Params& params) noexcept {
    ModSourceValues values{};
    for (int m = 0; m < kMacroCount; ++m)
        values[static_cast<std::size_t>(macroSource(m))] = static_cast<double>(params[macroParam(m)]);
    return values;
}

ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept {
    ModSourceValues values = restingSources(params);
    for (const ModSource m : kHeldMidiSources)
        values[static_cast<std::size_t>(m)] = held[static_cast<std::size_t>(m)];
    return values;
}

} // namespace rc
