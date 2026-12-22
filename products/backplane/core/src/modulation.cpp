// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "bn/modulation.h"

#include <cctype>

namespace bn {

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
    return {"Drive", "Punch", "Shift", "Morph", "Split", "Space", "Filter", "Chaos"};
}

ModRoutes defaultRoutes() noexcept {
    ModRoutes r{};
    int s = 0;
    const auto add = [&](ModSource src, ParamId dst, float amt) {
        if (const auto d = modDestFor(dst); d && s < kModSlotCount)
            r[static_cast<std::size_t>(s++)] = ModRoute{src, *d, amt, {}};
    };

    // 1. Drive: saturates Lane A LUT + LUT Drive
    add(ModSource::macro1, ParamId::laneAAmt1, 0.45f);
    add(ModSource::macro1, ParamId::curveDrive, 0.50f);
    // 2. Punch: boosts Lane B Transient Chirp & Pedal Drive
    add(ModSource::macro2, ParamId::laneBAmt1, 0.45f);
    add(ModSource::macro2, ParamId::laneBAmt2, 0.40f);
    // 3. Shift: sweeps Lane C Bode Shift & Phaser
    add(ModSource::macro3, ParamId::laneCAmt1, 0.50f);
    add(ModSource::macro3, ParamId::laneCAmt2, 0.45f);
    // 4. Morph: sweeps Lane A Z-Plane & Performance X
    add(ModSource::macro4, ParamId::laneAAmt2, 0.55f);
    add(ModSource::macro4, ParamId::perfX, 0.65f);
    // 5. Split: tightens Split Focus & shifts Low/High split
    add(ModSource::macro5, ParamId::splitFocus, 0.40f);
    add(ModSource::macro5, ParamId::splitHighHz, 0.30f);
    // 6. Space: widens Lane C + Master width
    add(ModSource::macro6, ParamId::laneCWidth, 0.55f);
    add(ModSource::macro6, ParamId::width, 0.45f);
    // 7. Filter: sweeps Master post-filter & resonance
    add(ModSource::macro7, ParamId::filterHz, -0.55f);
    add(ModSource::macro7, ParamId::filterRes, 0.45f);
    // 8. Chaos: introduces Cross-Lane Bus Feedback & Performance Y
    add(ModSource::macro8, ParamId::busFeedback, 0.65f);
    add(ModSource::macro8, ParamId::perfY, 0.70f);

    // Subtle organic motion on Z-Plane & Phaser
    add(ModSource::mod1, ParamId::laneATone2, 0.14f);
    add(ModSource::mod2, ParamId::laneCTone2, 0.16f);
    return r;
}

} // namespace bn
