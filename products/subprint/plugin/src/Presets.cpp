// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include "SubprintPresetsData.h"

namespace ln {

hba::host::FactoryPresets PresetTraits::factory() {
    return {SubprintPresetsData::namedResourceList, SubprintPresetsData::originalFilenames,
            SubprintPresetsData::namedResourceListSize, SubprintPresetsData::getNamedResource};
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::padTouch || id == ParamId::padHold || id == ParamId::touchPlay)
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[id]));
    }
    stores.curves.setAll(preset.curves);
    stores.matrix.setRoutes(preset.routes);
    stores.matrix.setMacroNames(preset.macroNames);
    if (stores.makePrints)
        stores.makePrints(preset);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            preset.params[static_cast<ParamId>(i)] = p->convertFrom0to1(p->getValue());
    preset.curves = stores.curves.all();
    preset.routes = stores.matrix.routes();
    preset.macroNames = stores.matrix.macroNames();
    preset.autoPrint = preset.params[ParamId::genMix] > 0.01f;
    if (stores.keepPrints)
        stores.keepPrints(preset);
    return preset;
}

} // namespace ln
