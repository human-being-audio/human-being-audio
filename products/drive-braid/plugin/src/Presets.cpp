// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include <hba/host/parameters.h>
#include <DriveBraidPresetsData.h>

namespace xd {

hba::host::FactoryPresets PresetTraits::factory() {
    return {DriveBraidPresetsData::namedResourceList, DriveBraidPresetsData::originalFilenames,
            DriveBraidPresetsData::namedResourceListSize, DriveBraidPresetsData::getNamedResource};
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (const auto& s : kParams) {
        if (!presetCarries(s.id) && s.id != ParamId::monitor)
            continue;
        const float value = s.id == ParamId::monitor ? s.def : preset.params[s.id];
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(s.key)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    }
    stores.curves.setAll(preset.curves);
    stores.routes.setRoutes(preset.routes);
    stores.routes.setMacroNames(preset.macroNames);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (const auto& s : kParams)
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(s.key)))
            preset.params[s.id] = parameter->convertFrom0to1(parameter->getValue());
    preset.curves = stores.curves.all();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    return preset;
}

} // namespace xd
