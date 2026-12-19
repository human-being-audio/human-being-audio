// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include "PrismVeinPresetsData.h"

#include <hba/host/parameters.h>

namespace pv {

hba::host::FactoryPresets PresetTraits::factory() {
    return {PrismVeinPresetsData::namedResourceList, PrismVeinPresetsData::originalFilenames,
            PrismVeinPresetsData::namedResourceListSize, PrismVeinPresetsData::getNamedResource};
}

void PresetTraits::apply(Stores& stores, const PresetData& preset) {
    for (const auto& spec : kParamSpecs) {
        if (!presetCarries(spec.id))
            continue;
        if (auto* p = stores.state.getParameter(std::string(spec.key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params.real(spec.id)));
    }
    stores.curves.setAll(preset.curves);
    stores.chords.set(preset.chords);
    stores.routes.setRoutes(preset.routes);
    stores.routes.setMacroNames(preset.macroNames);
}

PresetData PresetTraits::capture(const Stores& stores) {
    PresetData preset;
    for (const auto& spec : kParamSpecs) {
        if (const hba::host::ParameterReadout read(stores.state, std::string(spec.key)); read.valid())
            preset.params.set(spec.id, read.value(spec.def));
    }
    preset.curves = stores.curves.all();
    preset.chords = stores.chords.get();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    return preset;
}

} // namespace pv
