// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Presets.h"

#include "ValencePresetsData.h"

#include <hba/host/parameters.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace vl {

namespace {
const juce::Identifier kMacroNamesProp{"ValenceMacroNames"};
} // namespace

MacroNames readMacroNames(const juce::ValueTree& state) {
    MacroNames names{};
    const auto lines = juce::StringArray::fromLines(state.getProperty(kMacroNamesProp).toString());
    for (int k = 0; k < std::min(lines.size(), kMacroCount); ++k)
        names[static_cast<std::size_t>(k)] = lines[k].toStdString();
    return names;
}

void writeMacroNames(juce::ValueTree& state, const MacroNames& names) {
    juce::StringArray lines;
    for (const auto& n : names) // a name is one line
        lines.add(juce::String::fromUTF8(n.c_str()).replaceCharacters("\r\n", "  "));
    state.setProperty(kMacroNamesProp, lines.joinIntoString("\n"), nullptr);
}

hba::host::FactoryPresets PresetTraits::factory() {
    return {ValencePresetsData::namedResourceList, ValencePresetsData::originalFilenames,
            ValencePresetsData::namedResourceListSize, ValencePresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 9> kOrder{
        "Reese", "Neuro", "Acid", "Sub & 808", "UK & Electro", "Plucks", "Leads", "Pads", "Keys",
    };
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin());
}

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::touchPlay || id == ParamId::refPitch)
            continue;
        if (auto* p = stores.state.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(preset.params[id]));
    }
    stores.curves.setAll(preset.curves);
    if (stores.setMatrix)
        stores.setMatrix(preset.modMatrix);
    writeMacroNames(stores.state.state, preset.macroNames);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (const hba::host::ParameterReadout read(stores.state, std::string(kParams[i].key)); read.valid())
            preset.params[static_cast<ParamId>(i)] = read.value(kParams[i].def);
    preset.curves = stores.curves.all();
    if (stores.getMatrix)
        preset.modMatrix = stores.getMatrix();
    preset.macroNames = readMacroNames(stores.state.state);
    return preset;
}

} // namespace vl
