// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include "PhaseWeldPresetsData.h"

#include <utility>

namespace cd {

hba::host::FactoryPresets PresetTraits::factory() {
    return {PhaseWeldPresetsData::namedResourceList, PhaseWeldPresetsData::originalFilenames,
            PhaseWeldPresetsData::namedResourceListSize, PhaseWeldPresetsData::getNamedResource};
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    const bool keepRouting = std::exchange(stores.loaded, true);
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::auditionScene || id == ParamId::monitorTrigger)
            continue;
        if (keepRouting && (id == ParamId::triggerSource || id == ParamId::peerSendBus || id == ParamId::peerRole))
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[id]));
    }
    stores.curves.setAll(preset.curves);
    stores.matrix.setRoutes(preset.routes);
    stores.matrix.setMacroNames(preset.macroNames);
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

} // namespace cd
