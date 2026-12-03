// SPDX-License-Identifier: GPL-3.0-or-later
#include "Presets.h"

#include "Parameters.h"

#include <LivecutPresetsData.h>
#include <hba/core/preset_json.h>
#include <hba/host/parameters.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace livecut {

namespace {
const juce::Identifier kPresetName{"presetName"};
constexpr const char* kUserCategory = "User";

std::ptrdiff_t categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 5> kOrder{"Perform", "Jungle", "Neuro", "Glitch", "Resonance"};
    return std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin();
}
} // namespace

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Livecut Redux", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, RouteStore& routes)
    : state_(state), curves_(curves), routes_(routes) {
    scan();
}

Presets::~Presets() { *alive_ = false; }

std::optional<lc::PresetData> Presets::parseUser(std::string_view json) {
    std::string error;
    auto preset = lc::parsePresetJson(json, &error);
    if (!preset) {
        const auto root = hba::core::Json::parse(json, nullptr, false);
        const auto name = root.is_object() ? hba::core::jsonStringOr(root, "name", "(unnamed)") : "(unreadable)";
        // A user preset saved by Livecut Redux 2.1 or earlier is in other units and is not converted.
        juce::Logger::writeToLog("Livecut Redux skipped the user preset \"" + juce::String::fromUTF8(name.c_str()) +
                                 "\": " + juce::String(error));
    }
    return preset;
}

void Presets::scan() {
    presets_ = hba::host::scanFactoryPresets<lc::PresetData>(
        LivecutPresetsData::namedResourceList, LivecutPresetsData::originalFilenames,
        LivecutPresetsData::namedResourceListSize, LivecutPresetsData::getNamedResource,
        [](std::string_view json) {
            auto preset = lc::parsePresetJson(json);
            return preset && !preset->name.empty() ? preset : std::nullopt;
        },
        categoryRank, false);
    hba::host::appendUserPresets(
        presets_, userDirectory(), [this](std::string_view json) { return parseUser(json); }, kUserCategory, true);
    // As the host will hold them, so a preset's values are the values it plays.
    for (auto& preset : presets_)
        preset.params = settled(preset.params);
    syncIndexFromName();
}

std::vector<PresetEntry> Presets::entries() const {
    std::vector<PresetEntry> out;
    out.reserve(presets_.size());
    for (const auto& p : presets_)
        out.push_back({p.name, p.category});
    return out;
}

int Presets::indexOf(const std::string& name) const {
    const auto it =
        std::find_if(presets_.begin(), presets_.end(), [&](const lc::PresetData& p) { return p.name == name; });
    return it == presets_.end() ? -1 : static_cast<int>(it - presets_.begin());
}

void Presets::syncIndexFromName() { currentIndex_ = indexOf(currentName_); }

void Presets::setCurrentName(std::string name) {
    currentName_ = std::move(name);
    syncIndexFromName();
    state_.state.setProperty(kPresetName, juce::String::fromUTF8(currentName_.c_str()), nullptr);
}

void Presets::apply(const lc::PresetData& data) {
    for (const auto& spec : lc::kParamSpecs) {
        if (!lc::presetCarries(spec.id))
            continue;
        if (auto* p = state_.getParameter(hba::host::toJuce(spec.key)))
            p->setValueNotifyingHost(p->convertTo0to1(data.params.real(spec.id)));
    }
    curves_.setAll(data.curves);
    routes_.setRoutes(data.routes);
    routes_.setMacroNames(data.macroNames);
    setCurrentName(data.name);
}

void Presets::load(int index) {
    if (presets_.empty())
        return;
    const int clamped = std::clamp(index, 0, static_cast<int>(presets_.size()) - 1);
    // A copy: a rescan while it applies must not pull it from under us.
    const auto preset = presets_[static_cast<std::size_t>(clamped)];
    apply(preset);
    currentIndex_ = clamped;
}

void Presets::step(int delta) {
    const int next = hba::host::wrappedStepIndex(currentIndex_, delta, static_cast<int>(presets_.size()));
    if (next >= 0)
        load(next);
}

lc::PresetData Presets::capture(const std::string& name) const {
    lc::PresetData data;
    data.name = name;
    data.category = kUserCategory;
    for (const auto& spec : lc::kParamSpecs)
        if (const auto* raw = state_.getRawParameterValue(hba::host::toJuce(spec.key)))
            data.params.set(spec.id, raw->load(std::memory_order_relaxed));
    data.curves = curves_.all();
    data.routes = routes_.routes();
    data.macroNames = routes_.macroNames();
    return data;
}

bool Presets::saveToFile(const juce::File& target) {
    if (target == juce::File{})
        return false;
    const auto trimmed = target.getFileNameWithoutExtension().trim();
    if (trimmed.isEmpty())
        return false;
    const auto file = target.hasFileExtension(".json") ? target : target.withFileExtension(".json");
    if (!file.getParentDirectory().createDirectory())
        return false;
    const auto data = capture(trimmed.toStdString());
    if (!file.replaceWithText(juce::String::fromUTF8(lc::serialisePresetJson(data).c_str())))
        return false;
    scan();
    setCurrentName(data.name);
    return true;
}

void Presets::saveUserPresetAsync() {
    const auto dir = userDirectory();
    dir.createDirectory();
    const auto suggested = juce::File::createLegalFileName(
        currentName_.empty() ? juce::String("Custom Cut") : juce::String::fromUTF8(currentName_.c_str()));
    chooser_ = std::make_unique<juce::FileChooser>("Save Livecut Redux Preset", dir.getChildFile(suggested + ".json"),
                                                   "*.json");
    const auto alive = alive_;
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                              juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, alive](const juce::FileChooser& chooser) {
                              if (!*alive)
                                  return;
                              const auto file = chooser.getResult();
                              if (file != juce::File{})
                                  saveToFile(file);
                          });
}

void Presets::reloadFromState() {
    currentName_ = state_.state.hasProperty(kPresetName)
                       ? state_.state.getProperty(kPresetName).toString().toStdString()
                       : std::string{};
    syncIndexFromName();
}

} // namespace livecut
