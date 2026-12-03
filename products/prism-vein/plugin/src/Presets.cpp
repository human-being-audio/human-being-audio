// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "PrismVeinPresetsData.h"

#include <hba/core/preset_json.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace pv {

namespace {
const juce::Identifier kPresetProp{"PrismVeinPresetName"};

std::optional<PresetData> parse(std::string_view json) { return parsePresetJson(json); }

// The library's categories, in the order a producer meets them.
int categoryOrder(const std::string& cat) {
    static constexpr std::array<std::string_view, 6> kOrder{"Resonate", "Drums", "Bass", "Vocode", "Freeze", "Utility"};
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), cat) - kOrder.begin());
}
} // namespace

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Prism Vein", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, ChordStore& chords, RouteStore& routes)
    : state_(state), curves_(curves), chords_(chords), routes_(routes) {
    scanPresets();
    // Apply preset 0 so the values the engine reads match what the host and editor show. applyPreset calls
    // setValueNotifyingHost, which is safe here: no host is attached yet.
    if (!presets_.empty())
        applyPreset(presets_[0], 0);
}

Presets::~Presets() { *alive_ = false; }

std::optional<PresetData> Presets::parseUser(std::string_view json) {
    std::string error;
    auto preset = parsePresetJson(json, &error);
    if (!preset) {
        const auto root = hba::core::Json::parse(json, nullptr, false);
        const auto name = root.is_object() ? hba::core::jsonStringOr(root, "name", "(unnamed)") : "(unreadable)";
        // A user preset saved by Prism Vein 1 has other engines and parameters and is not converted.
        juce::Logger::writeToLog("Prism Vein skipped the user preset \"" + juce::String(name) +
                                 "\": " + juce::String(error));
    }
    return preset;
}

void Presets::scanPresets() {
    presets_ = hba::host::scanFactoryPresets<PresetData>(
        PrismVeinPresetsData::namedResourceList, PrismVeinPresetsData::originalFilenames,
        PrismVeinPresetsData::namedResourceListSize, PrismVeinPresetsData::getNamedResource, parse, categoryOrder,
        true);
    hba::host::appendUserPresets(
        presets_, userDirectory(), [this](std::string_view json) { return parseUser(json); }, "User", false);
}

std::vector<ui::PresetEntry> Presets::entries() const {
    std::vector<ui::PresetEntry> out;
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
    currentIndex_ = -1; // not one of the bank's (stepping starts from the first)
}

void Presets::setCurrentName(std::string name) {
    currentName_ = std::move(name);
    syncIndexFromName();
    state_.state.setProperty(kPresetProp, juce::String(currentName_), nullptr);
}

void Presets::applyPreset(const PresetData& data, int index) {
    for (const auto& spec : kParamSpecs) {
        if (!presetCarries(spec.id))
            continue;
        if (auto* p = state_.getParameter(std::string(spec.key)))
            p->setValueNotifyingHost(p->convertTo0to1(data.params.real(spec.id)));
    }
    curves_.setAll(data.curves);
    chords_.set(data.chords);
    routes_.setRoutes(data.routes);
    routes_.setMacroNames(data.macroNames);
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

void Presets::saveUserPresetAsync() {
    const auto dir = userDirectory();
    dir.createDirectory();
    chooser_ = std::make_unique<juce::FileChooser>(
        "Save Prism Vein Preset",
        dir.getChildFile(juce::File::createLegalFileName(currentName_.empty() ? "My Prism" : currentName_) + ".json"),
        "*.json");
    const auto alive = alive_;
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, alive](const juce::FileChooser& fc) {
                              if (!*alive)
                                  return;
                              const auto file = fc.getResult();
                              if (file == juce::File{})
                                  return;
                              PresetData data;
                              data.name = file.getFileNameWithoutExtension().toStdString();
                              data.category = "User";
                              for (const auto& spec : kParamSpecs) {
                                  if (auto* raw = state_.getRawParameterValue(std::string(spec.key)))
                                      data.params.set(spec.id, raw->load(std::memory_order_relaxed));
                              }
                              data.curves = curves_.all();
                              data.chords = chords_.get();
                              data.routes = routes_.routes();
                              data.macroNames = routes_.macroNames();
                              if (!file.replaceWithText(serialisePresetJson(data))) {
                                  juce::AlertWindow::showMessageBoxAsync(
                                      juce::MessageBoxIconType::WarningIcon, "Preset not saved",
                                      "Could not write " + file.getFullPathName() +
                                          ". Check that the folder is writable, then save again.");
                                  return;
                              }
                              scanPresets();
                              setCurrentName(data.name);
                          });
}

void Presets::reloadFromState() {
    if (state_.state.hasProperty(kPresetProp))
        currentName_ = state_.state.getProperty(kPresetProp).toString().toStdString();
    else
        currentName_.clear();
    syncIndexFromName();
}

} // namespace pv
