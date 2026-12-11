// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "TorusGlidePresetsData.h"

#include <hba/host/parameters.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace tg {

hba::host::FactoryPresets PresetTraits::factory() {
    return {TorusGlidePresetsData::namedResourceList, TorusGlidePresetsData::originalFilenames,
            TorusGlidePresetsData::namedResourceListSize, TorusGlidePresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 3> kOrder{"Spiral", "Copedent",
                                                            "M\xc3\xb6"
                                                            "bius"};
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin());
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    const bool prevSuppress =
        stores.suppressPack != nullptr ? stores.suppressPack->exchange(true, std::memory_order_relaxed) : false;
    for (const auto& spec : kParamSpecs) {
        if (!presetCarries(spec.id))
            continue;
        if (auto* p = stores.state.getParameter(std::string(spec.key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params.real(spec.id)));
    }
    if (stores.pendingPack != nullptr)
        stores.pendingPack->store(-1, std::memory_order_release);
    if (stores.suppressPack != nullptr)
        stores.suppressPack->store(prevSuppress, std::memory_order_relaxed);
    stores.curves.setAll(preset.curves);
    stores.matrix.set(preset.matrix);
    stores.routes.setRoutes(preset.routes);
    stores.routes.setMacroNames(preset.macroNames);
}

PresetData PresetTraits::capture(const Stores& stores) {
    PresetData preset;
    for (const auto& spec : kParamSpecs)
        if (const hba::host::ParameterReadout read(stores.state, std::string(spec.key)); read.valid())
            preset.params.set(spec.id, read.value(spec.def));
    preset.curves = stores.curves.all();
    preset.matrix = stores.matrix.get();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    return preset;
}

} // namespace tg
