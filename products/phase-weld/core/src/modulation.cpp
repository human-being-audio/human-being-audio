// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cd/modulation.h"

#include <cctype>

namespace cd {

namespace {
bool eqIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}
} // namespace

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (eqIgnoreCase(kModSources[i].name, name))
            return static_cast<ModSource>(i);
    return std::nullopt;
}

MacroNames defaultMacroNames() noexcept {
    return {"Force", "Part", "SubLock", "Focus", "Punch", "Glue", "Filter", "Space"};
}

ModRoutes defaultRoutes() noexcept {
    ModRoutes r{};
    int s = 0;
    const auto add = [&](ModSource src, ParamId dst, float amt) {
        if (const auto d = modDestFor(dst); d && s < kModSlotCount)
            r[static_cast<std::size_t>(s++)] = ModRoute{src, *d, amt, {}};
    };

    add(ModSource::macro1, ParamId::force, -0.50f);
    add(ModSource::macro1, ParamId::sensitivity, 0.35f);
    add(ModSource::macro2, ParamId::parting, 0.45f);
    add(ModSource::macro2, ParamId::partWidth, 0.55f);
    add(ModSource::macro3, ParamId::subLock, 0.35f);
    add(ModSource::macro3, ParamId::subDuck, 0.45f);
    add(ModSource::macro4, ParamId::focusLowHz, 0.45f);
    add(ModSource::macro4, ParamId::focusHighHz, -0.40f);
    add(ModSource::macro5, ParamId::transPunch, 0.65f);
    add(ModSource::macro5, ParamId::transWeight, -0.25f);
    add(ModSource::macro6, ParamId::drive, 0.55f);
    add(ModSource::macro6, ParamId::bodyGlue, 0.45f);
    add(ModSource::macro7, ParamId::filterHz, -0.75f);
    add(ModSource::macro7, ParamId::filterRes, 0.35f);
    add(ModSource::macro8, ParamId::width, 0.60f);
    add(ModSource::macro8, ParamId::toneTilt, 0.35f);
    return r;
}

} // namespace cd
