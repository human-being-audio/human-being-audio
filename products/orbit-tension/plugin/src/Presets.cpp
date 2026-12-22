// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include <hba/host/parameters.h>
#include <OrbitTensionPresetsData.h>

namespace co {

hba::host::FactoryPresets PresetTraits::factory() {
    return {OrbitTensionPresetsData::namedResourceList, OrbitTensionPresetsData::originalFilenames,
            OrbitTensionPresetsData::namedResourceListSize, OrbitTensionPresetsData::getNamedResource};
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    const auto* lockParam = stores.state.getParameter("mixLock");
    const bool keepMix = lockParam != nullptr && lockParam->getValue() >= 0.5f;
    for (const auto& s : kParams) {
        if (!presetCarries(s.id) || (keepMix && s.id == ParamId::mix))
            continue;
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(s.key)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(preset.params[s.id]));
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

} // namespace co
