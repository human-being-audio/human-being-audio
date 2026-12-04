// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "ConduitPresetsData.h"

#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace cd {

namespace {
const juce::Identifier kPresetProp{"ConduitPresetName"};

int categoryOrder(const std::string& cat) {
    static constexpr std::array<std::string_view, 7> kOrder{"Stereo Parting",
                                                            "Kick-Sub Phase Lock",
                                                            "Vocal & Lead Pocket",
                                                            "Sympathetic Magnet",
                                                            "STN & Drum Glue",
                                                            "Master Bus Field",
                                                            "User"};
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), cat) - kOrder.begin());
}
} // namespace

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Conduit", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, Matrix& matrix)
    : state_(state), curves_(curves), matrix_(matrix) {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        params_[i] = state_.getParameter(std::string(kParams[i].key));
    scanPresets();
    if (const auto first = at(0))
        applyPreset(*first, 0, false);
}

void Presets::scanPresets() {
    auto fresh = hba::host::scanFactoryPresets<Preset>(
        ConduitPresetsData::namedResourceList, ConduitPresetsData::originalFilenames,
        ConduitPresetsData::namedResourceListSize, ConduitPresetsData::getNamedResource, parsePreset, categoryOrder,
        true);
    hba::host::appendUserPresets(fresh, userDirectory(), parsePreset, "User", true);
    const juce::ScopedLock sl(nameLock_);
    presets_ = std::move(fresh);
    syncIndexFromName();
}

std::vector<ui::PresetInfo> Presets::entries() const {
    const juce::ScopedLock sl(nameLock_);
    std::vector<ui::PresetInfo> out;
    out.reserve(presets_.size());
    for (const auto& p : presets_)
        out.push_back({p.name, p.category});
    return out;
}

std::optional<Preset> Presets::at(int index) const {
    const juce::ScopedLock sl(nameLock_);
    if (index < 0 || index >= static_cast<int>(presets_.size()))
        return std::nullopt;
    return presets_[static_cast<std::size_t>(index)];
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
    std::string updated;
    {
        const juce::ScopedLock sl(nameLock_);
        currentName_ = std::move(name);
        syncIndexFromName();
        updated = currentName_;
    }
    if (updateTree)
        state_.state.setProperty(kPresetProp, juce::String(updated), nullptr);
}

void Presets::applyPreset(const Preset& data, int index, bool preserveRouting) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::auditionScene || id == ParamId::monitorTrigger)
            continue;
        // Keep the track's live Sidechain / Self / Peer Bus wiring intact while auditioning presets!
        if (preserveRouting && (id == ParamId::triggerSource || id == ParamId::peerSendBus || id == ParamId::peerRole))
            continue;
        if (auto* p = params_[i])
            p->setValueNotifyingHost(p->convertTo0to1(data.params[id]));
    }
    curves_.setAll(data.curves);
    matrix_.setRoutes(data.routes);
    matrix_.setMacroNames(data.macroNames);
    {
        const juce::ScopedLock sl(nameLock_);
        currentIndex_ = index;
        currentName_ = data.name;
    }
    state_.state.setProperty(kPresetProp, juce::String(data.name), nullptr);
}

void Presets::load(int index) {
    Preset chosen;
    int clamped = -1;
    {
        const juce::ScopedLock sl(nameLock_);
        if (presets_.empty())
            return;
        clamped = std::clamp(index, 0, static_cast<int>(presets_.size()) - 1);
        chosen = presets_[static_cast<std::size_t>(clamped)];
    }
    applyPreset(chosen, clamped);
}

void Presets::step(int delta) {
    Preset chosen;
    int next = -1;
    {
        const juce::ScopedLock sl(nameLock_);
        next = hba::host::wrappedStepIndex(currentIndex_, delta, static_cast<int>(presets_.size()));
        if (next < 0 || next >= static_cast<int>(presets_.size()))
            return;
        chosen = presets_[static_cast<std::size_t>(next)];
    }
    applyPreset(chosen, next);
}

void Presets::loadInit() {
    Preset init;
    applyPreset(init, -1);
}

bool Presets::save(const juce::String& name) {
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;
    const auto legal = juce::File::createLegalFileName(trimmed).trim();
    if (legal.isEmpty())
        return false;

    Preset data;
    data.name = trimmed.toStdString();
    data.category = "User";
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (auto* p = params_[i])
            data.params[static_cast<ParamId>(i)] = p->convertFrom0to1(p->getValue());
    }
    data.curves = curves_.all();
    data.routes = matrix_.routes();
    data.macroNames = matrix_.macroNames();
    const auto dir = userDirectory();
    if (!dir.createDirectory())
        return false;
    const auto file = dir.getChildFile(legal + ".json");
    if (!file.replaceWithText(serialisePreset(data)))
        return false;
    scanPresets();
    setCurrentName(data.name);
    return true;
}

bool Presets::removeUserPreset(int index) {
    std::string targetName;
    {
        const juce::ScopedLock sl(nameLock_);
        if (index < 0 || index >= static_cast<int>(presets_.size()))
            return false;
        const auto& entry = presets_[static_cast<std::size_t>(index)];
        if (entry.category != "User")
            return false;
        targetName = entry.name;
    }
    const auto legal = juce::File::createLegalFileName(targetName).trim();
    const auto file = userDirectory().getChildFile(legal + ".json");
    if (file.existsAsFile())
        file.deleteFile();
    scanPresets();
    return true;
}

} // namespace cd
