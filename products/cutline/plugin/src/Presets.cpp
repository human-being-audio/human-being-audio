// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "Parameters.h"
#include "cl/renamed.h"
#include <CutlinePresetsData.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace cl {

namespace {
const juce::Identifier kPresetName{"presetName"};
constexpr const char* kUserCategory = "User";
constexpr const char* kDefaultPreset = "Default Beat";

std::ptrdiff_t categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 8> kOrder{"Drum & Bass", "Halftime",   "Jungle",      "Breaks",
                                                            "Club",        "Bass Music", "Strike Body", "MIDI Slicer"};
    return std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin();
}
} // namespace

std::optional<Preset> Presets::parseUser(std::string_view json) { return parsePreset(json); }

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Cutline", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, PatternStore& patterns, Matrix& matrix)
    : state_(state), curves_(curves), patterns_(patterns), matrix_(matrix) {
    scan();
}

void Presets::scan() {
    presets_ = hba::host::scanFactoryPresets<Preset>(
        CutlinePresetsData::namedResourceList, nullptr, CutlinePresetsData::namedResourceListSize,
        CutlinePresetsData::getNamedResource, parsePreset, categoryRank, false);
    hba::host::appendUserPresets(presets_, userDirectory(), parseUser, kUserCategory, true);
}

std::string Presets::currentName() const {
    return state_.state.getProperty(kPresetName, kDefaultPreset).toString().toStdString();
}

void Presets::setCurrentName(const std::string& name) { state_.state.setProperty(kPresetName, toJuce(name), nullptr); }

void Presets::clearCurrentName() { state_.state.removeProperty(kPresetName, nullptr); }

void Presets::reloadFromState() {
    if (!state_.state.hasProperty(kPresetName))
        return;
    const auto saved = state_.state.getProperty(kPresetName).toString().toStdString();
    if (const auto now = hba::host::presetNameNow(presets_, saved, kRenamedPresets); now != saved)
        setCurrentName(now);
}

int Presets::currentIndex() const {
    const auto name = currentName();
    const auto found = std::find_if(presets_.begin(), presets_.end(), [&](const Preset& p) { return p.name == name; });
    return found == presets_.end() ? -1 : static_cast<int>(found - presets_.begin());
}

void Presets::load(int index) {
    if (index < 0 || index >= static_cast<int>(presets_.size()))
        return;
    const auto& preset = presets_[static_cast<std::size_t>(index)];
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (isPerformanceParam(static_cast<ParamId>(i)))
            continue; // a load neither engages nor releases Hold, nor moves the pad
        if (auto* parameter = state_.getParameter(toJuce(kParams[i].key)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(preset.params.values[i]));
    }
    curves_.setAll(preset.curves);
    matrix_.setRoutes(preset.routes);
    matrix_.setMacroNames(preset.macroNames);
    patterns_.set(preset.bank);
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
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (isPerformanceParam(static_cast<ParamId>(i)))
            continue; // played, not saved: see isPerformanceParam
        if (auto* parameter = state_.getParameter(toJuce(kParams[i].key)))
            preset.params.values[i] = parameter->convertFrom0to1(parameter->getValue());
    }
    preset.curves = curves_.all();
    preset.routes = matrix_.routes();
    preset.macroNames = matrix_.macroNames();
    preset.bank = patterns_.bank();

    auto result = hba::host::writeUserPreset(userDirectory(), preset.name, serialisePreset(preset), replace);
    if (!result)
        return result;
    scan();
    setCurrentName(preset.name);
    return result;
}

} // namespace cl
