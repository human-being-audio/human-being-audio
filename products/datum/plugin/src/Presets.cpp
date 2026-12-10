// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "DatumPresetsData.h"

#include <hba/host/parameters.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace dt {

hba::host::FactoryPresets PresetTraits::factory() {
    return {DatumPresetsData::namedResourceList, DatumPresetsData::originalFilenames,
            DatumPresetsData::namedResourceListSize, DatumPresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 5> kOrder{
        "Neurofunk", "Analog Twin-T", "Halftime & UKG", "Techno & Industrial", "Acoustic & Reference",
    };
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin());
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::seqRun || id == ParamId::refBassMode)
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParamSpecs[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[id]));
    }
    stores.stateStore.setAll(preset.patch());
    stores.stateStore.setMacroNames(preset.macroNames);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i)
        if (const hba::host::ParameterReadout read(stores.state, std::string(kParamSpecs[i].key)); read.valid())
            preset.params[static_cast<ParamId>(i)] = read.value(kParamSpecs[i].def);
    const auto bundle = stores.stateStore.all();
    preset.pitchCurve = bundle.pitchCurve;
    preset.ampCurve = bundle.ampCurve;
    preset.pattern = bundle.pattern;
    preset.routes = bundle.routes;
    preset.curves = bundle.curves;
    preset.macroNames = stores.stateStore.macroNames();
    return preset;
}

} // namespace dt
