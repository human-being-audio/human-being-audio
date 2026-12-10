// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include <hba/host/parameters.h>
#include <PoleFieldPresetsData.h>

#include <algorithm>
#include <array>

namespace pf {

hba::host::FactoryPresets PresetTraits::factory() {
    return {PoleFieldPresetsData::namedResourceList, PoleFieldPresetsData::originalFilenames,
            PoleFieldPresetsData::namedResourceListSize, PoleFieldPresetsData::getNamedResource};
}

std::ptrdiff_t PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 7> kOrder{"Neuro",    "Talk",     "Phase", "Metal",
                                                            "Env & FM", "Acoustic", "Breaks"};
    return std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin();
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (const auto& s : kParams) {
        if (!presetCarries(s.id))
            continue;
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(s.key)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(preset.params[s.id]));
    }
    stores.curves.setAll(preset.curves);
    stores.routes.setRoutes(preset.routes);
    stores.routes.setMacroNames(preset.macroNames);
    if (preset.imprint.hasAny())
        stores.imprint.set(preset.imprint, preset.name);
    else
        stores.imprint.clear();
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (const auto& s : kParams)
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(s.key)))
            preset.params[s.id] = parameter->convertFrom0to1(parameter->getValue());
    preset.curves = stores.curves.all();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    preset.imprint = stores.imprint.get();
    return preset;
}

} // namespace pf
