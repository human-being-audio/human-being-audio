// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include "TractFormPresetsData.h"

#include <hba/host/parameters.h>

namespace tf {

hba::host::FactoryPresets PresetTraits::factory() {
    return {TractFormPresetsData::namedResourceList, TractFormPresetsData::originalFilenames,
            TractFormPresetsData::namedResourceListSize, TractFormPresetsData::getNamedResource};
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (!presetCarries(static_cast<ParamId>(i)))
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[static_cast<ParamId>(i)]));
    }
    stores.curves.setAll(preset.curves);
    stores.fseq.setAll(preset.sequence);
    stores.routes.setRoutes(preset.routes);
    stores.routes.setMacroNames(preset.macroNames);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParamCount; ++i)
        if (const hba::host::ParameterReadout read(stores.state, std::string(kParams[i].key)); read.valid())
            preset.params[static_cast<ParamId>(i)] = read.value(kParams[i].def);
    preset.curves = stores.curves.all();
    preset.sequence = stores.fseq.all();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    return preset;
}

} // namespace tf
