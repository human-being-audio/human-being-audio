#include "Presets.h"

#include <BinaryData.h>
#include <hba/host/parameters.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace tf {

hba::host::FactoryPresets PresetTraits::factory() {
    return {BinaryData::namedResourceList, nullptr, BinaryData::namedResourceListSize, BinaryData::getNamedResource};
}

std::ptrdiff_t PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 6> kOrder{"Rollers", "Classic", "Vocal",
                                                            "Reese",   "Sub",     "Pluck & Stab"};
    return std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin();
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
