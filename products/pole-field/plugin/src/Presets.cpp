// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "Parameters.h"
#include "pf/renamed.h"
#include <PoleFieldPresetsData.h>
#include <hba/core/preset_json.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace pf {

namespace {
const juce::Identifier kPresetName{"presetName"};
constexpr const char* kUserCategory = "User";
constexpr const char* kDefaultPreset = "Neuro Chew";

std::ptrdiff_t categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 7> kOrder{"Neuro",    "Talk",     "Phase", "Metal",
                                                            "Env & FM", "Acoustic", "Breaks"};
    return std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin();
}

std::optional<Preset> parseFactory(std::string_view json) { return parsePreset(json); }
} // namespace

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Pole Field", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, ImprintStore& imprint,
                 RouteStore& routes)
    : state_(state), curves_(curves), imprint_(imprint), routes_(routes) {
    scan();
    // A new instance plays the preset it shows (Neuro Chew: its values, routes and macros), not the bare defaults.
    // load calls setValueNotifyingHost, which is safe here: no host is attached yet. A host's restore replaces it.
    load(currentIndex());
}

std::optional<Preset> Presets::parseUser(std::string_view json) {
    std::string error;
    auto preset = parsePreset(json, &error);
    if (!preset) {
        const auto root = hba::core::Json::parse(json, nullptr, false);
        const auto name = root.is_object() ? hba::core::jsonStringOr(root, "name", "(unnamed)") : "(unreadable)";
        juce::Logger::writeToLog("Pole Field skipped the user preset \"" + juce::String(name) +
                                 "\": " + juce::String(error));
    }
    return preset;
}

void Presets::scan() {
    presets_ = hba::host::scanFactoryPresets<Preset>(
        PoleFieldPresetsData::namedResourceList, nullptr, PoleFieldPresetsData::namedResourceListSize,
        PoleFieldPresetsData::getNamedResource, parseFactory, categoryRank, false);
    // The preset a new instance opens on leads the list (and its category, the first), so the arrows beside its name
    // walk on from it and come back to it.
    const auto opening =
        std::find_if(presets_.begin(), presets_.end(), [](const Preset& p) { return p.name == kDefaultPreset; });
    if (opening != presets_.end())
        std::rotate(presets_.begin(), opening, opening + 1);
    hba::host::appendUserPresets(
        presets_, userDirectory(), hba::host::earlierUserPresetDirectory("Pole Field"),
        [this](std::string_view json) { return parseUser(json); }, kUserCategory);
}

std::string Presets::currentName() const {
    return hba::host::presetNameNow(
        presets_, state_.state.getProperty(kPresetName, kDefaultPreset).toString().toStdString(), kRenamedPresets);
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
    if (preset.imprint.hasAny())
        imprint_.set(preset.imprint, preset.name);
    else
        imprint_.clear();
    setCurrentName(preset.name);
}

void Presets::step(int delta) {
    const int next = hba::host::wrappedStepIndex(currentIndex(), delta, static_cast<int>(presets_.size()));
    if (next >= 0)
        load(next);
}

hba::host::PresetSaveResult Presets::save(const std::string& name, bool replace) {
    Preset preset;
    preset.name = hba::host::trimPresetName(name);
    preset.category = kUserCategory;
    for (const auto& s : kParams)
        if (auto* parameter = state_.getParameter(toJuce(s.key)))
            preset.params[s.id] = parameter->convertFrom0to1(parameter->getValue());
    preset.curves = curves_.all();
    preset.routes = routes_.routes();
    preset.macroNames = routes_.macroNames();
    preset.imprint = imprint_.get();

    auto result = hba::host::writeUserPreset(userDirectory(), preset.name, serialisePreset(preset), replace);
    if (!result)
        return result;
    scan();
    setCurrentName(preset.name);
    return result;
}

} // namespace pf
