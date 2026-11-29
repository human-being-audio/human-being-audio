// SPDX-License-Identifier: GPL-3.0-or-later
#include "Presets.h"

#include "Parameters.h"

#include <LivecutPresetsData.h>
#include <hba/host/preset_bank.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace livecut {

namespace {
using Json = nlohmann::ordered_json;
using hba::host::toJuce;
const juce::Identifier kPresetName{"presetName"};
constexpr const char* kUserCategory = "User";

std::optional<PresetEntry> parsePreset(std::string_view text) {
    const auto parsed = Json::parse(text.begin(), text.end(), nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object())
        return std::nullopt;
    PresetEntry entry;
    if (parsed.contains("name") && parsed["name"].is_string())
        entry.name = parsed["name"].get<std::string>();
    if (parsed.contains("category") && parsed["category"].is_string())
        entry.category = parsed["category"].get<std::string>();
    entry.json = std::string(text);
    return entry;
}

std::ptrdiff_t categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 5> kOrder{"Pad", "Jungle", "Neuro", "Glitch", "Resonance"};
    return std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin();
}

// The processing configuration: changing either swaps the prepared stream and its latency.
bool isProcessingConfiguration(const juce::String& id) {
    return id == ids::mode || id == ids::resonanceSpectralEnabled;
}

void applyPresetJson(juce::AudioProcessorValueTreeState& state, std::string_view text) {
    const auto parsed = Json::parse(text.begin(), text.end(), nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object())
        return;

    // Reset parameters to clean defaults first so omitted fields never carry stale state. The
    // processing configuration stays as it is unless the preset names it.
    for (auto* param : state.processor.getParameters()) {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
        if (ranged != nullptr && !isProcessingConfiguration(ranged->getParameterID()))
            ranged->setValueNotifyingHost(ranged->getDefaultValue());
    }

    for (auto it = parsed.begin(); it != parsed.end(); ++it) {
        const std::string key = it.key();
        if (key == "name" || key == "category")
            continue;
        auto* ranged = state.getParameter(toJuce(key));
        if (ranged == nullptr)
            continue;
        const auto& val = it.value();
        if (auto* choiceParam = dynamic_cast<juce::AudioParameterChoice*>(ranged)) {
            if (val.is_string()) {
                const auto target = toJuce(val.get<std::string>());
                const int idx = choiceParam->choices.indexOf(target);
                if (idx >= 0)
                    choiceParam->setValueNotifyingHost(choiceParam->convertTo0to1(static_cast<float>(idx)));
            } else if (val.is_number()) {
                const float clamped =
                    std::clamp(val.get<float>(), 0.0f, static_cast<float>(choiceParam->choices.size() - 1));
                choiceParam->setValueNotifyingHost(choiceParam->convertTo0to1(clamped));
            }
        } else if (ranged->isBoolean()) {
            if (val.is_boolean())
                ranged->setValueNotifyingHost(val.get<bool>() ? 1.0f : 0.0f);
            else if (val.is_number())
                ranged->setValueNotifyingHost(val.get<float>() > 0.5f ? 1.0f : 0.0f);
        } else if (val.is_number()) {
            const float raw = ranged->getNormalisableRange().snapToLegalValue(val.get<float>());
            ranged->setValueNotifyingHost(ranged->convertTo0to1(raw));
        }
    }
}

std::string serialiseStateJson(juce::AudioProcessorValueTreeState& state, const std::string& name) {
    Json obj = Json::object();
    obj["name"] = name;
    obj["category"] = kUserCategory;
    for (auto* param : state.processor.getParameters()) {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
        if (ranged == nullptr)
            continue;
        const std::string key = ranged->getParameterID().toStdString();
        const float norm = ranged->getValue();
        const float defNorm = ranged->getDefaultValue();
        if (std::abs(norm - defNorm) < 1.0e-5f)
            continue;
        if (auto* choiceParam = dynamic_cast<juce::AudioParameterChoice*>(ranged)) {
            const int idx = std::clamp(juce::roundToInt(choiceParam->convertFrom0to1(norm)), 0,
                                       std::max(0, choiceParam->choices.size() - 1));
            obj[key] = choiceParam->choices[idx].toStdString();
        } else if (ranged->isBoolean()) {
            obj[key] = norm > 0.5f;
        } else if (auto* intParam = dynamic_cast<juce::AudioParameterInt*>(ranged)) {
            obj[key] = juce::roundToInt(intParam->convertFrom0to1(norm));
        } else {
            obj[key] = ranged->convertFrom0to1(norm);
        }
    }
    return obj.dump(4) + "\n";
}
} // namespace

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Livecut Redux", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state) : state_(state) { scan(); }

void Presets::scan() {
    entries_ = hba::host::scanFactoryPresets<PresetEntry>(
        LivecutPresetsData::namedResourceList, nullptr, LivecutPresetsData::namedResourceListSize,
        LivecutPresetsData::getNamedResource,
        [](std::string_view text) {
            auto entry = parsePreset(text);
            return entry && !entry->name.empty() ? entry : std::nullopt;
        },
        categoryRank, false);
    hba::host::appendUserPresets(entries_, userDirectory(), parsePreset, kUserCategory, true);
}

std::string Presets::currentName() const {
    return state_.state.getProperty(kPresetName, defaultName).toString().toStdString();
}

void Presets::setCurrentName(const std::string& name) { state_.state.setProperty(kPresetName, toJuce(name), nullptr); }

int Presets::currentIndex() const { return indexOf(currentName()); }

int Presets::indexOf(const std::string& name) const {
    const auto it =
        std::find_if(entries_.begin(), entries_.end(), [&](const PresetEntry& e) { return e.name == name; });
    return it == entries_.end() ? -1 : static_cast<int>(it - entries_.begin());
}

void Presets::load(int index) {
    if (index < 0 || index >= static_cast<int>(entries_.size()))
        return;
    const auto& entry = entries_[static_cast<std::size_t>(index)];
    applyPresetJson(state_, entry.json);
    setCurrentName(entry.name);
}

void Presets::step(int delta) {
    const int next = hba::host::wrappedStepIndex(currentIndex(), delta, static_cast<int>(entries_.size()));
    if (next >= 0)
        load(next);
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
    if (!file.replaceWithText(toJuce(serialiseStateJson(state_, trimmed.toStdString()))))
        return false;
    scan();
    setCurrentName(trimmed.toStdString());
    return true;
}

} // namespace livecut
