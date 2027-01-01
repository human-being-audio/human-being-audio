// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"
#include "SampleStore.h"

#include "KymogramPresetsData.h"

#include <hba/host/parameters.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace vn {

hba::host::FactoryPresets PresetTraits::factory() {
    return {KymogramPresetsData::namedResourceList, KymogramPresetsData::originalFilenames,
            KymogramPresetsData::namedResourceListSize, KymogramPresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 12> kOrder{
        "Init",          "Bass",     "Breaks", "Keys & Stabs", "Pads",     "Leads",
        "Plucks & Hits", "Textures", "Loops",  "Granular",     "Additive", "Spectral",
    };
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin());
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    stores.samples.keepPresetSource();
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (!presetCarries(static_cast<ParamId>(i)))
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[static_cast<ParamId>(i)]));
    }
    stores.curves.setAll(preset.curves);
    stores.routes.setRoutes(preset.routes);
    stores.routes.setMacroNames(preset.macroNames);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParamCount; ++i)
        if (const hba::host::ParameterReadout read(stores.state, std::string(kParams[i].key)); read.valid())
            preset.params[static_cast<ParamId>(i)] = read.value(kParams[i].def);
    preset.curves = stores.curves.all();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    return preset;
}

} // namespace vn
