// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "ValencePresetsData.h"
#include "vl/renamed.h"

#include <hba/host/parameters.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace vl {

namespace {
const juce::Identifier kPresetProp{"ValencePresetName"};
const juce::Identifier kMacroNamesProp{"ValenceMacroNames"};

int categoryOrder(const std::string& cat) {
    static constexpr std::array<std::string_view, 9> kOrder{
        "Reese", "Neuro", "Acid", "Sub & 808", "UK & Electro", "Plucks", "Leads", "Pads", "Keys",
    };
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), cat) - kOrder.begin());
}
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

std::optional<Preset> Presets::parseUser(std::string_view json) { return parsePreset(json); }

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Valence", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, std::function<ModMatrix()> getMatrix,
                 std::function<void(const ModMatrix&)> setMatrix)
    : state_(state), curves_(curves), getMatrix_(std::move(getMatrix)), setMatrix_(std::move(setMatrix)) {
    scanPresets();
    if (!presets_.empty())
        applyPreset(presets_[0], 0);
}

void Presets::scanPresets() {
    presets_ = hba::host::scanFactoryPresets<Preset>(
        ValencePresetsData::namedResourceList, ValencePresetsData::originalFilenames,
        ValencePresetsData::namedResourceListSize, ValencePresetsData::getNamedResource, parsePreset, categoryOrder,
        true);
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
    currentIndex_ = -1;
    for (std::size_t i = 0; i < presets_.size(); ++i) {
        if (presets_[i].name == currentName_) {
            currentIndex_ = static_cast<int>(i);
            return;
        }
    }
}

void Presets::setCurrentName(std::string name) {
    currentName_ = std::move(name);
    syncIndexFromName();
    state_.state.setProperty(kPresetProp, juce::String(currentName_), nullptr);
}

void Presets::applyPreset(const Preset& data, int index) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality)
            continue;
        if (auto* p = state_.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(data.params[id]));
    }
    curves_.setAll(data.curves);
    if (setMatrix_)
        setMatrix_(data.modMatrix);
    writeMacroNames(state_.state, data.macroNames);
    currentIndex_ = index;
    currentName_ = data.name;
    state_.state.setProperty(kPresetProp, juce::String(currentName_), nullptr);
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
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (const hba::host::ParameterReadout read(state_, std::string(kParams[i].key)); read.valid())
            data.params[static_cast<ParamId>(i)] = read.value(kParams[i].def);
    }
    data.curves = curves_.all();
    if (getMatrix_)
        data.modMatrix = getMatrix_();
    data.macroNames = readMacroNames(state_.state);

    auto result = hba::host::writeUserPreset(userDirectory(), data.name, serialisePreset(data), replace);
    if (!result)
        return result;
    scanPresets();
    currentName_ = data.name;
    currentIndex_ = -1;
    for (std::size_t i = 0; i < presets_.size(); ++i) {
        if (presets_[i].category == "User" && presets_[i].name == currentName_) {
            currentIndex_ = static_cast<int>(i);
            break;
        }
    }
    if (currentIndex_ < 0)
        syncIndexFromName();
    state_.state.setProperty(kPresetProp, juce::String(currentName_), nullptr);
    return result;
}

void Presets::reloadFromState() {
    if (state_.state.hasProperty(kPresetProp))
        currentName_ = hba::host::presetNameNow(
            presets_, state_.state.getProperty(kPresetProp).toString().toStdString(), kRenamedPresets);
    else
        currentName_.clear();
    syncIndexFromName();
}

} // namespace vl
