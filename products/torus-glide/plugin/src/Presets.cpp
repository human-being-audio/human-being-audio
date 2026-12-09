// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "TorusGlidePresetsData.h"

#include <hba/core/preset_json.h>
#include <hba/host/parameters.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace tg {

namespace {
const juce::Identifier kPresetProp{"TorusGlidePresetName"};

std::optional<PresetData> parse(std::string_view json) { return parsePresetJson(json); }

int categoryOrder(const std::string& cat) {
    static constexpr std::array<std::string_view, 3> kOrder{"Spiral", "Copedent",
                                                            "M\xc3\xb6"
                                                            "bius"};
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), cat) - kOrder.begin());
}
} // namespace

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Torus Glide", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, MatrixStore& matrix, RouteStore& routes)
    : state_(state), curves_(curves), matrix_(matrix), routes_(routes) {
    scanPresets();
    // Apply preset 0 so the APVTS values the engine reads match what the host and editor show.
    // applyPreset calls setValueNotifyingHost, which is safe here: no host is attached yet.
    if (!presets_.empty())
        applyPreset(presets_[0], 0);
}

std::optional<PresetData> Presets::parseUser(std::string_view json) {
    std::string error;
    auto preset = parsePresetJson(json, &error);
    if (!preset) {
        const auto root = hba::core::Json::parse(json, nullptr, false);
        const auto name = root.is_object() ? hba::core::jsonStringOr(root, "name", "(unnamed)") : "(unreadable)";
        juce::Logger::writeToLog("Torus Glide skipped the user preset \"" + juce::String(name) +
                                 "\": " + juce::String(error));
    }
    return preset;
}

void Presets::scanPresets() {
    presets_ = hba::host::scanFactoryPresets<PresetData>(
        TorusGlidePresetsData::namedResourceList, TorusGlidePresetsData::originalFilenames,
        TorusGlidePresetsData::namedResourceListSize, TorusGlidePresetsData::getNamedResource, parse, categoryOrder,
        true);
    hba::host::appendUserPresets(presets_, userDirectory(), parseUser, "User", false);
}

std::vector<ui::PresetEntry> Presets::entries() const {
    std::vector<ui::PresetEntry> out;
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

void Presets::applyPreset(const PresetData& data, int index) {
    const bool prevSuppress =
        suppressPack_ != nullptr ? suppressPack_->exchange(true, std::memory_order_relaxed) : false;
    for (const auto& spec : kParamSpecs) {
        if (!presetCarries(spec.id))
            continue;
        if (auto* p = state_.getParameter(std::string(spec.key)))
            p->setValueNotifyingHost(p->convertTo0to1(data.params.real(spec.id)));
    }
    if (pendingPack_ != nullptr)
        pendingPack_->store(-1, std::memory_order_release);
    if (suppressPack_ != nullptr)
        suppressPack_->store(prevSuppress, std::memory_order_relaxed);
    curves_.setAll(data.curves);
    matrix_.set(data.matrix);
    routes_.setRoutes(data.routes);
    routes_.setMacroNames(data.macroNames);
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
    PresetData data;
    data.name = hba::host::trimPresetName(name);
    data.category = "User";
    for (const auto& spec : kParamSpecs) {
        if (const hba::host::ParameterReadout read(state_, std::string(spec.key)); read.valid())
            data.params.set(spec.id, read.value(spec.def));
    }
    data.curves = curves_.all();
    data.matrix = matrix_.get();
    data.routes = routes_.routes();
    data.macroNames = routes_.macroNames();
    auto result = hba::host::writeUserPreset(userDirectory(), data.name, serialisePresetJson(data), replace);
    if (!result)
        return result;
    scanPresets();
    currentName_ = data.name;
    currentIndex_ = -1;
    for (std::size_t i = 0; i < presets_.size(); ++i) {
        if (presets_[i].name == currentName_ && presets_[i].category == "User") {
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
        currentName_ = state_.state.getProperty(kPresetProp).toString().toStdString();
    else
        currentName_.clear();
    syncIndexFromName();
}

} // namespace tg
