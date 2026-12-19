// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include "BenchPresetsData.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace bn {

hba::host::FactoryPresets PresetTraits::factory() {
    return {BenchPresetsData::namedResourceList, BenchPresetsData::originalFilenames,
            BenchPresetsData::namedResourceListSize, BenchPresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 6> kOrder{"STN Surgical", "Neuro Bass",     "Breakbeat & Drums",
                                                            "Chaos FM/PLL", "LUT Shaper Lab", "Multiband Master"};
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin());
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::auditionLoop)
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[id]));
    }
    stores.curves.setAll(preset.curves);
    stores.matrix.setRoutes(preset.routes);
    stores.matrix.setMacroNames(preset.macroNames);
    stores.matrix.setLutCurve(preset.lutCurve);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            preset.params[static_cast<ParamId>(i)] = p->convertFrom0to1(p->getValue());
    preset.curves = stores.curves.all();
    preset.routes = stores.matrix.routes();
    preset.macroNames = stores.matrix.macroNames();
    preset.lutCurve = stores.matrix.lutCurve();
    return preset;
}

} // namespace bn
