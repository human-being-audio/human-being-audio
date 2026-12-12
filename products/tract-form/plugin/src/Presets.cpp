#include "Presets.h"

#include <BinaryData.h>
#include <hba/host/parameters.h>

namespace tf {

hba::host::FactoryPresets PresetTraits::factory() {
    return {BinaryData::namedResourceList, nullptr, BinaryData::namedResourceListSize, BinaryData::getNamedResource};
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (static_cast<ParamId>(i) == ParamId::quality)
            continue;
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(kParams[i].key)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(preset.params.values[i]));
    }
    stores.curves.setAll(preset.curves);
    stores.matrix.setRoutes(preset.routes);
    stores.matrix.setMacroNames(preset.macroNames);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(kParams[i].key)))
            preset.params.values[i] = parameter->convertFrom0to1(parameter->getValue());
    preset.curves = stores.curves.all();
    preset.routes = stores.matrix.routes();
    preset.macroNames = stores.matrix.macroNames();
    return preset;
}

} // namespace tf
