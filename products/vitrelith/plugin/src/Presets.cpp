// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include "VitrelithPresetsData.h"

#include <hba/host/parameters.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace vt {

hba::host::FactoryPresets PresetTraits::factory() {
    return {VitrelithPresetsData::namedResourceList, VitrelithPresetsData::originalFilenames,
            VitrelithPresetsData::namedResourceListSize, VitrelithPresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 12> kOrder{
        "Init", "Techno", "Sequences", "Bass",  "Keys",   "Percussion",
        "Pads", "Leads",  "Glass",     "Bowed", "Voices", "Machines",
    };
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin());
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (!presetCarries(id))
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[id]));
    }
    stores.curves.setAll(preset.curves);
    stores.freeCurves.setAll(preset.freeCurves);
    stores.routes.setRoutes(preset.routes);
    stores.routes.setMacroNames(preset.macroNames);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (const hba::host::ParameterReadout read(stores.state, std::string(kParams[i].key)); read.valid())
            preset.params[static_cast<ParamId>(i)] = read.value(kParams[i].def);
    }
    preset.curves = stores.curves.all();
    preset.freeCurves = stores.freeCurves.all();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    return preset;
}

} // namespace vt
