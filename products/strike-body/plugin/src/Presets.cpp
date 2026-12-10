// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "StrikeBodyPresetsData.h"

#include <hba/host/parameters.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace sb {

hba::host::FactoryPresets PresetTraits::factory() {
    return {StrikeBodyPresetsData::namedResourceList, StrikeBodyPresetsData::originalFilenames,
            StrikeBodyPresetsData::namedResourceListSize, StrikeBodyPresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 5> kOrder{"Snare", "Clap & Slap", "Metallic", "Toms", "FX & Hats"};
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin());
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (const auto& spec : paramSpecs()) {
        if (spec.id == ParamId::quality || spec.id == ParamId::bypass)
            continue;
        if (auto* p = stores.state.getParameter(std::string(spec.key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params.real(spec.id)));
    }
    stores.matrix.setRoutes(preset.routes);
    stores.matrix.setMacroNames(preset.macroNames);
    stores.curves.setAll(preset.curves);
}

PresetData PresetTraits::capture(const Stores& stores) {
    PresetData preset;
    for (const auto& spec : paramSpecs())
        if (const hba::host::ParameterReadout read(stores.state, std::string(spec.key)); read.valid())
            preset.params.set(spec.id, read.value(spec.def));
    preset.routes = stores.matrix.routes();
    preset.macroNames = stores.matrix.macroNames();
    preset.curves = stores.curves.all();
    return preset;
}

} // namespace sb
