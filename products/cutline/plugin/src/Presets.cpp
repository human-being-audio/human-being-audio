// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include <hba/host/parameters.h>

#include <CutlinePresetsData.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace cl {

hba::host::FactoryPresets PresetTraits::factory() {
    return {CutlinePresetsData::namedResourceList, nullptr, CutlinePresetsData::namedResourceListSize,
            CutlinePresetsData::getNamedResource};
}

std::ptrdiff_t PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 8> kOrder{"Drum & Bass", "Halftime",   "Jungle",      "Breaks",
                                                            "Club",        "Bass Music", "Strike Body", "MIDI Slicer"};
    return std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin();
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (isPerformanceParam(static_cast<ParamId>(i)))
            continue;
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(kParams[i].key)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(preset.params.values[i]));
    }
    stores.curves.setAll(preset.curves);
    stores.matrix.setRoutes(preset.routes);
    stores.matrix.setMacroNames(preset.macroNames);
    stores.patterns.set(preset.bank);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (isPerformanceParam(static_cast<ParamId>(i)))
            continue; // played, not saved: see isPerformanceParam
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(kParams[i].key)))
            preset.params.values[i] = parameter->convertFrom0to1(parameter->getValue());
    }
    preset.curves = stores.curves.all();
    preset.routes = stores.matrix.routes();
    preset.macroNames = stores.matrix.macroNames();
    preset.bank = stores.patterns.bank();
    return preset;
}

} // namespace cl
