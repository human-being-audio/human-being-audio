// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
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

void KitStore::set(const Kit& kit) {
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

void KitStore::reloadFromState() {
    kit_ = read(state_.state).value_or(Kit{});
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

// A locked pad keeps its sound, its role, every value of its own and the routes that reach them: a load changes only
// the kit-wide values, the pattern and the other pads.
void PresetTraits::apply(Stores& stores, const Preset& preset) {
    const auto& now = stores.kit.get();
    const auto held = [&](ParamId id) {
        const int pad = padOf(id);
        return pad >= 0 && now.pads[static_cast<std::size_t>(pad)].locked;
    };
    for (const auto& s : kParams)
        if (presetCarries(s.id) && !held(s.id))
            if (auto* parameter = stores.state.getParameter(hba::host::toJuce(s.key)))
                parameter->setValueNotifyingHost(parameter->convertTo0to1(preset.params[s.id]));
    stores.curves.setAll(preset.curves);
    const auto reachesHeld = [&](const ModRoute& r) {
        return r.source != ModSource::off && held(Matrix::destInfo(r.dest).param);
    };
    auto routes = preset.routes;
    for (auto& r : routes)
        if (reachesHeld(r))
            r = {};
    const auto current = stores.routes.routes();
    for (std::size_t slot = 0; slot < current.size(); ++slot) {
        if (!reachesHeld(current[slot]))
            continue;
        // In its own slot where the preset leaves it free, else in the first free one.
        auto free = routes[slot].source == ModSource::off
                        ? routes.begin() + static_cast<std::ptrdiff_t>(slot)
                        : std::ranges::find_if(routes, [](const ModRoute& r) { return r.source == ModSource::off; });
        if (free != routes.end())
            *free = current[slot];
    }
    stores.routes.setRoutes(routes);
    stores.routes.setMacroNames(preset.macroNames);
    auto kit = preset.kit;
    if (kit.seed == 0)
        kit.seed = recipeSeed(preset.name);
    for (std::size_t i = 0; i < kPads; ++i)
        if (now.pads[i].locked) {
            kit.pads[i] = now.pads[i];
            kit.labels[i] = now.labels[i];
        }
    stores.kit.set(kit);
}

Preset PresetTraits::capture(const Stores& stores) {
    Preset preset;
    for (const auto& s : kParams)
        if (auto* parameter = stores.state.getParameter(hba::host::toJuce(s.key));
            parameter != nullptr && presetCarries(s.id))
            preset.params[s.id] = parameter->convertFrom0to1(parameter->getValue());
    preset.curves = stores.curves.all();
    preset.routes = stores.routes.routes();
    preset.macroNames = stores.routes.macroNames();
    preset.kit = stores.kit.get();
    return preset;
}

} // namespace kd
