// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include "KickStencilPresetsData.h"

#include <hba/host/parameters.h>

namespace dt {

hba::host::FactoryPresets PresetTraits::factory() {
    return {KickStencilPresetsData::namedResourceList, KickStencilPresetsData::originalFilenames,
            KickStencilPresetsData::namedResourceListSize, KickStencilPresetsData::getNamedResource};
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::seqRun || id == ParamId::refBassMode)
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParamSpecs[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[id]));
    }
    stores.kick.set({preset.pitchCurve, preset.ampCurve, preset.pattern});
    stores.modulation.setRoutes(preset.routes);
    stores.curves.setAll(preset.curves);
    stores.modulation.setMacroNames(preset.macroNames);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i)
        if (const hba::host::ParameterReadout read(stores.state, std::string(kParamSpecs[i].key)); read.valid())
            preset.params[static_cast<ParamId>(i)] = read.value(kParamSpecs[i].def);
    const auto kick = stores.kick.get();
    preset.pitchCurve = kick.pitchCurve;
    preset.ampCurve = kick.ampCurve;
    preset.pattern = kick.pattern;
    preset.routes = stores.modulation.routes();
    preset.curves = stores.curves.all();
    preset.macroNames = stores.modulation.macroNames();
    return preset;
}

} // namespace dt
