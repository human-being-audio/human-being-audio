// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "StrandPresetsData.h"

#include <hba/host/parameters.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace sn {

hba::host::FactoryPresets PresetTraits::factory() {
    return {StrandPresetsData::namedResourceList, StrandPresetsData::originalFilenames,
            StrandPresetsData::namedResourceListSize, StrandPresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 11> kOrder{
        "Bass", "Keys", "Pads", "Plucks", "Leads", "Chords", "Textures", "Init", "SEQ", "Arpeggios", "ARP",
    };
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin());
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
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

} // namespace sn
