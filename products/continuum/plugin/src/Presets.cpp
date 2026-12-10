// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "ContinuumPresetsData.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace cn {

hba::host::FactoryPresets PresetTraits::factory() {
    return {ContinuumPresetsData::namedResourceList, ContinuumPresetsData::originalFilenames,
            ContinuumPresetsData::namedResourceListSize, ContinuumPresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 4> kOrder{"Transport", "Corpus", "Sculpt", "Cascade"};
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
    if (stores.onAutoCapture)
        stores.onAutoCapture(preset.params, preset.autoCapture);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            preset.params[static_cast<ParamId>(i)] = p->convertFrom0to1(p->getValue());
    preset.curves = stores.curves.all();
    preset.routes = stores.matrix.routes();
    preset.macroNames = stores.matrix.macroNames();
    return preset;
}

} // namespace cn
