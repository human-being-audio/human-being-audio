// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "CatenaryPresetsData.h"

#include <hba/host/parameters.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace ct {

namespace {
const juce::Identifier kPresetProp{"CatenaryPresetName"};

int categoryOrder(const std::string& cat) {
    static constexpr std::array<std::string_view, 8> kOrder{
        "Init", "Techno", "Sequences", "Bass", "Keys", "Percussion", "Pads", "Leads",
    };
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), cat) - kOrder.begin());
}
} // namespace

std::optional<Preset> Presets::parseUser(std::string_view json) { return parsePreset(json); }

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Catenary", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, FreeCurveStore& freeCurves,
                 RouteStore& modulation)
    : state_(state), curves_(curves), freeCurves_(freeCurves), modulation_(modulation) {
    scanPresets();
    if (!presets_.empty())
        applyPreset(presets_[0], 0);
}

void Presets::scanPresets() {
    presets_ = hba::host::scanFactoryPresets<Preset>(
        CatenaryPresetsData::namedResourceList, CatenaryPresetsData::originalFilenames,
        CatenaryPresetsData::namedResourceListSize, CatenaryPresetsData::getNamedResource,
        [](std::string_view json) { return parsePreset(json); }, categoryOrder, true);
    hba::host::appendUserPresets(presets_, userDirectory(), parseUser, "User", false);
}

std::vector<ui::PresetInfo> Presets::entries() const {
    std::vector<ui::PresetInfo> out;
    out.reserve(presets_.size());
    for (const auto& p : presets_)
        out.push_back({p.name, p.category});
    return out;
}

void Presets::syncIndexFromName() {
    for (std::size_t i = 0; i < presets_.size(); ++i) {
        if (presets_[i].name == currentName_) {
            currentIndex_ = static_cast<int>(i);
            return;
        }
    }
}

void Presets::setCurrentName(std::string name) {
    juce::String propVal;
    {
        std::scoped_lock lock(nameMutex_);
        currentName_ = std::move(name);
        syncIndexFromName();
        propVal = juce::String(currentName_);
    }
    state_.state.setProperty(kPresetProp, propVal, nullptr);
}

void Presets::applyPreset(const Preset& data, int index) {
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (!presetCarries(id))
            continue;
        if (auto* p = state_.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(data.params[id]));
    }
    curves_.setAll(data.curves);
    freeCurves_.setAll(data.freeCurves);
    modulation_.setRoutes(data.routes);
    modulation_.setMacroNames(data.macroNames);
    currentIndex_ = index;
    setCurrentName(data.name);
}

void Presets::load(int index) {
    if (presets_.empty())
        return;
    const int clamped = std::clamp(index, 0, static_cast<int>(presets_.size()) - 1);
    applyPreset(presets_[static_cast<std::size_t>(clamped)], clamped);
}

void Presets::step(int delta) {
    const int next = hba::host::wrappedStepIndex(currentIndex_, delta, static_cast<int>(presets_.size()));
    if (next >= 0)
        load(next);
}

hba::host::PresetSaveResult Presets::save(const std::string& name, bool replace) {
    Preset data;
    data.name = hba::host::trimPresetName(name);
    data.category = "User";
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (const hba::host::ParameterReadout read(state_, std::string(kParams[i].key)); read.valid())
            data.params[static_cast<ParamId>(i)] = read.value(kParams[i].def);
    }
    data.curves = curves_.all();
    data.freeCurves = freeCurves_.all();
    data.routes = modulation_.routes();
    data.macroNames = modulation_.macroNames();

    auto result = hba::host::writeUserPreset(userDirectory(), data.name, serializePreset(data), replace);
    if (!result)
        return result;
    scanPresets();
    setCurrentName(data.name);
    return result;
}

void Presets::reloadFromState() {
    std::scoped_lock lock(nameMutex_);
    if (state_.state.hasProperty(kPresetProp))
        currentName_ = state_.state.getProperty(kPresetProp).toString().toStdString();
    else
        currentName_.clear();
    syncIndexFromName();
}

} // namespace ct
