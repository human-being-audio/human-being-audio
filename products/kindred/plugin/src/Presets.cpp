// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include <KindredPresetsData.h>

#include <hba/host/parameters.h>
#include <hba/host/preset_bank.h>

#include <algorithm>

namespace kd {

namespace {
const juce::Identifier kKitProperty{"KindredKit"};
}

KitStore::KitStore(juce::AudioProcessorValueTreeState& state) : state_(state) { write(); }

void KitStore::set(const Kit& kit, std::uint64_t seed) {
    seed_ = seed;
    if (kit == kit_)
        return;
    kit_ = kit;
    write();
    if (onChange)
        onChange();
}

void KitStore::keep(const Kit& kit) {
    if (kit == kit_)
        return;
    kit_ = kit;
    write();
}

void KitStore::reloadFromState(std::uint64_t seed) {
    kit_ = read(state_.state).value_or(Kit{});
    seed_ = seed;
    ++revision_;
}

std::optional<Kit> KitStore::read(const juce::ValueTree& session) {
    if (!session.hasProperty(kKitProperty))
        return Kit{};
    return parseKit(session.getProperty(kKitProperty).toString().toStdString());
}

void KitStore::write() {
    ++revision_;
    state_.state.setProperty(kKitProperty, juce::String::fromUTF8(serialiseKit(kit_).c_str()), nullptr);
}

hba::host::FactoryPresets PresetTraits::factory() {
    return {KindredPresetsData::namedResourceList, KindredPresetsData::originalFilenames,
            KindredPresetsData::namedResourceListSize, KindredPresetsData::getNamedResource};
}

int PresetTraits::categoryRank(const std::string& category) {
    const auto it = std::ranges::find(kCategories, category);
    return static_cast<int>(it - kCategories.begin());
}

juce::File PresetTraits::userDirectory() { return hba::host::studioUserDirectory("Kindred", "Kits"); }

void PresetTraits::apply(Stores& stores, const Preset& preset) {
    for (const auto& s : kParams)
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(s.key)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(preset.params[s.id]));
    stores.curves.setAll(preset.curves);
    stores.routes.setRoutes(preset.routes);
    stores.routes.setMacroNames(preset.macroNames);
    auto kit = preset.kit;
    const auto& now = stores.kit.get();
    for (std::size_t i = 0; i < kPads; ++i)
        if (now.pads[i].locked) {
            kit.pads[i] = now.pads[i];
            kit.labels[i] = now.labels[i];
        }
    stores.kit.set(kit, recipeSeed(preset.name));
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (const auto& s : kParams)
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(s.key)))
            preset.params[s.id] = parameter->convertFrom0to1(parameter->getValue());
    preset.curves = stores.curves.all();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    preset.kit = stores.kit.get();
    return preset;
}

} // namespace kd
