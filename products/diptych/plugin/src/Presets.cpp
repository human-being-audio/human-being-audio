// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "Parameters.h"
#include <DiptychPresetsData.h>
#include <hba/core/preset_json.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace dp {

namespace {
const juce::Identifier kPresetName{"presetName"};
constexpr const char* kUserCategory = "User";
constexpr const char* kDefaultPreset = "Init";

// The library's order: Init first, then every other category by its name (a preset by its name within one).
std::pair<int, std::string> categoryRank(const std::string& category) { return {category == "Init" ? 0 : 1, category}; }

std::optional<Preset> parseFactory(std::string_view json) { return parsePreset(json); }
} // namespace

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Diptych", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, RouteStore& routes)
    : state_(state), curves_(curves), routes_(routes) {
    scan();
    // A new instance plays the preset it shows (Init: its values, routes and macros), not the bare defaults.
    // load calls setValueNotifyingHost, which is safe here: no host is attached yet. A host's restore replaces it.
    load(currentIndex());
}

std::optional<Preset> Presets::parseUser(std::string_view json) {
    std::string error;
    auto preset = parsePreset(json, &error);
    if (!preset) {
        const auto root = hba::core::Json::parse(json, nullptr, false);
        const auto name = root.is_object() ? hba::core::jsonStringOr(root, "name", "(unnamed)") : "(unreadable)";
        juce::Logger::writeToLog("Diptych skipped the user preset \"" + juce::String(name) +
                                 "\": " + juce::String(error));
    }
    return preset;
}

void Presets::scan() {
    presets_ = hba::host::scanFactoryPresets<Preset>(
        DiptychPresetsData::namedResourceList, nullptr, DiptychPresetsData::namedResourceListSize,
        DiptychPresetsData::getNamedResource, parseFactory, categoryRank, false);
    hba::host::appendUserPresets(
        presets_, userDirectory(), [this](std::string_view json) { return parseUser(json); }, kUserCategory, true);
}

std::string Presets::currentName() const {
    return state_.state.getProperty(kPresetName, kDefaultPreset).toString().toStdString();
}

void Presets::setCurrentName(const std::string& name) { state_.state.setProperty(kPresetName, toJuce(name), nullptr); }

int Presets::currentIndex() const {
    const auto name = currentName();
    const auto found = std::find_if(presets_.begin(), presets_.end(), [&](const Preset& p) { return p.name == name; });
    return found == presets_.end() ? -1 : static_cast<int>(found - presets_.begin());
}

void Presets::load(int index) {
    if (index < 0 || index >= static_cast<int>(presets_.size()))
        return;
    const auto& preset = presets_[static_cast<std::size_t>(index)];
    for (const auto& s : kParams) {
        if (!presetCarries(s.id))
            continue;
        if (auto* parameter = state_.getParameter(toJuce(s.key)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(preset.params[s.id]));
    }
    curves_.setAll(preset.curves);
    routes_.setRoutes(preset.routes);
    routes_.setMacroNames(preset.macroNames);
    setCurrentName(preset.name);
}

void Presets::step(int delta) {
    const int next = hba::host::wrappedStepIndex(currentIndex(), delta, static_cast<int>(presets_.size()));
    if (next >= 0)
        load(next);
}

bool Presets::save(const juce::String& name) {
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;

    Preset preset;
    preset.name = trimmed.toStdString();
    preset.category = kUserCategory;
    for (const auto& s : kParams)
        if (auto* parameter = state_.getParameter(toJuce(s.key)))
            preset.params[s.id] = parameter->convertFrom0to1(parameter->getValue());
    preset.curves = curves_.all();
    preset.routes = routes_.routes();
    preset.macroNames = routes_.macroNames();

    const auto directory = userDirectory();
    if (!directory.createDirectory())
        return false;
    const auto file = directory.getChildFile(juce::File::createLegalFileName(trimmed) + ".json");
    if (!file.replaceWithText(toJuce(serialisePreset(preset))))
        return false;

    scan();
    setCurrentName(preset.name);
    return true;
}

} // namespace dp
