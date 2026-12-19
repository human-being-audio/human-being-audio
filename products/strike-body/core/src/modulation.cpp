// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sb/modulation.h"

namespace sb {

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (kModSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

MacroNames defaultMacroNames() {
    return {"Macro 1", "Macro 2", "Macro 3", "Macro 4", "Macro 5", "Macro 6", "Macro 7", "Macro 8"};
}

ModCurves defaultModCurves() {
    using hba::dsp::curves::make;
    ModCurves curves;
    // The envelopes fall from full to nothing over their time: Env 1 like a struck membrane, Env 2 sharper.
    curves[static_cast<std::size_t>(ModCurve::env1)] = make({{0.0f, 1.0f, -0.5f}, {0.9999f, 0.0f}});
    curves[static_cast<std::size_t>(ModCurve::env2)] = make({{0.0f, 1.0f, -0.8f}, {0.9999f, 0.0f}});
    curves[static_cast<std::size_t>(ModCurve::lfo)] = hba::dsp::curves::sine();
    return curves;
}

} // namespace sb
