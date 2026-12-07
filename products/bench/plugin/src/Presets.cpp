// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "BenchPresetsData.h"
#include "bn/renamed.h"

#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace bn {

namespace {
const juce::Identifier kPresetProp{"BenchPresetName"};

int categoryOrder(const std::string& cat) {
    static constexpr std::array<std::string_view, 7> kOrder{"STN Surgical", "Neuro Bass",     "Breakbeat & Drums",
                                                            "Chaos FM/PLL", "LUT Shaper Lab", "Multiband Master",
                                                            "User"};
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), cat) - kOrder.begin());
}
} // namespace

std::optional<Preset> Presets::parseUser(std::string_view json) { return parsePreset(json); }

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Bench", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, Matrix& matrix)
    : state_(state), curves_(curves), matrix_(matrix) {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        params_[i] = state_.getParameter(std::string(kParams[i].key));
    scanPresets();
    if (!presets_.empty())
        applyPreset(presets_[0], 0);
}

void Presets::scanPresets() {
    presets_ = hba::host::scanFactoryPresets<Preset>(
        BenchPresetsData::namedResourceList, BenchPresetsData::originalFilenames,
        BenchPresetsData::namedResourceListSize, BenchPresetsData::getNamedResource, parsePreset, categoryOrder, true);
    hba::host::appendUserPresets(presets_, userDirectory(), parseUser, "User", true);
}

std::vector<ui::PresetInfo> Presets::entries() const {
    std::vector<ui::PresetInfo> out;
    out.reserve(presets_.size());
    for (const auto& p : presets_)
        out.push_back({p.name, p.category});
    return out;
}

const Preset* Presets::at(int index) const {
    if (index < 0 || index >= static_cast<int>(presets_.size()))
        return nullptr;
    return &presets_[static_cast<std::size_t>(index)];
}

std::string Presets::nameNow(std::string name) const {
    return hba::host::presetNameNow(presets_, std::move(name), kRenamedPresets);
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

void Presets::setCurrentName(std::string name, bool updateTree) {
    {
        const juce::ScopedLock sl(nameLock_);
        currentName_ = std::move(name);
        syncIndexFromName();
    }
    if (updateTree)
        state_.state.setProperty(kPresetProp, juce::String(currentName()), nullptr);
}

void Presets::applyPreset(const Preset& data, int index) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::auditionLoop)
            continue;
        if (auto* p = params_[i])
            p->setValueNotifyingHost(p->convertTo0to1(data.params[id]));
    }
    curves_.setAll(data.curves);
    matrix_.setRoutes(data.routes);
    matrix_.setMacroNames(data.macroNames);
    matrix_.setLutCurve(data.lutCurve);
    {
        const juce::ScopedLock sl(nameLock_);
        currentIndex_ = index;
        currentName_ = data.name;
    }
    state_.state.setProperty(kPresetProp, juce::String(data.name), nullptr);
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
        if (auto* p = params_[i])
            data.params[static_cast<ParamId>(i)] = p->convertFrom0to1(p->getValue());
    }
    data.curves = curves_.all();
    data.routes = matrix_.routes();
    data.macroNames = matrix_.macroNames();
    data.lutCurve = matrix_.lutCurve();

    auto result = hba::host::writeUserPreset(userDirectory(), data.name, serialisePreset(data), replace);
    if (!result)
        return result;
    scanPresets();
    setCurrentName(data.name);
    return result;
}

} // namespace bn
