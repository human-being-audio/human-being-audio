// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include "HatfluxPresetsData.h"

#include <hba/host/parameters.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace ss {

hba::host::FactoryPresets PresetTraits::factory() {
    return {HatfluxPresetsData::namedResourceList, HatfluxPresetsData::originalFilenames,
            HatfluxPresetsData::namedResourceListSize, HatfluxPresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 11> kOrder{
        "Init",         "Closed Hats",  "Open & Pedal",  "Cymbals & Rides",  "Shakers & Cabasa", "UKG Top-Loops",
        "Techno Loops", "DnB & Jungle", "House Grooves", "Industrial Metal", "MPE Kits",
    };
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin());
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    const bool keepGroove = stores.grooveLocked.load(std::memory_order_acquire);
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (!presetCarries(id))
            continue;
        if (keepGroove && isGrooveParam(id))
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[id]));
    }
    stores.curves.setAll(preset.curves);
    if (!keepGroove)
        stores.groove.set(preset.groove);
    stores.routes.setRoutes(preset.routes);
    stores.routes.setMacroNames(preset.macroNames);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (const hba::host::ParameterReadout read(stores.state, std::string(kParams[i].key)); read.valid())
            preset.params[static_cast<ParamId>(i)] = read.value(kParams[i].def);
    }
    preset.curves = stores.curves.all();
    preset.groove = stores.groove.get();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    return preset;
}

} // namespace ss
