// SPDX-License-Identifier: GPL-3.0-or-later
#include "lc/modulation.h"

namespace lc {

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 1; i < kModSources.size(); ++i)
        if (kModSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map) noexcept {
    ModRoute route;
    const auto dest = modDestFor(param);
    if (!dest)
        return route;
    route.source = source;
    route.dest = *dest;
    route.amount = std::clamp(amount, -1.0f, 1.0f);
    route.map = map;
    return route;
}

ModSourceValues restingSources(const Params& params) noexcept {
    ModSourceValues values{};
    for (int k = 0; k < kMacroCount; ++k)
        values[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(params[macroParam(k)]);
    return values;
}

ModRoutes defaultRoutes() noexcept { return {}; }

MacroNames defaultMacroNames() { return {}; }

} // namespace lc
