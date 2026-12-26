// SPDX-License-Identifier: GPL-3.0-or-later
#include "Presets.h"

#include "Parameters.h"
#include "lc/renamed.h"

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
    static constexpr std::array<std::string_view, 11> kOrder{"Manual",  "Locked", "Breaks",   "Half time",
                                                             "Texture", "Groove", "Perform",  "Jungle",
                                                             "Neuro",   "Glitch", "Resonance"};
    return std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin();
}
} // namespace

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Livecut Redux", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, RouteStore& routes)
    : state_(state), curves_(curves), routes_(routes) {
    scan();
}

std::optional<lc::PresetData> Presets::parseUser(std::string_view json) {
    std::string error;
    auto preset = lc::parsePresetJson(json, &error);
    if (!preset) {
        const auto root = hba::core::Json::parse(json, nullptr, false);
        const auto name = root.is_object() ? hba::core::jsonStringOr(root, "name", "(unnamed)") : "(unreadable)";
        juce::Logger::writeToLog("Livecut Redux skipped the user preset \"" + juce::String::fromUTF8(name.c_str()) +
                                 "\": " + juce::String(error));
    }
    return preset;
}

// The factory's presets never change, so a process reads them once, for its first instance.
const std::vector<lc::PresetData>& Presets::factoryPresets() {
    static const auto bank = [] {
        auto presets = hba::host::scanFactoryPresets<lc::PresetData>(
            LivecutPresetsData::namedResourceList, LivecutPresetsData::originalFilenames,
            LivecutPresetsData::namedResourceListSize, LivecutPresetsData::getNamedResource,
            [](std::string_view json) {
                auto preset = lc::parsePresetJson(json);
                return preset && !preset->name.empty() ? preset : std::nullopt;
            },
            categoryRank, false);
        // The arrows and All should show the three ways to play within the
        // first three clicks. The category tabs still filter by musical purpose.
        // Host program numbers remain in the separate programs.txt order.
        constexpr std::array<std::string_view, 9> opening{"First Response",      "Cut Breaks",        "Phrase Player",
                                                          "Straight Eighths",    "Ghost Roll 16s",    "Cut And Answer",
                                                          "Straight Sixteenths", "Break 172 Chopper", "Drum Exchange"};
        auto rank = [&](const auto& preset) {
            return std::find(opening.begin(), opening.end(), preset.name) - opening.begin();
        };
        std::stable_sort(presets.begin(), presets.end(),
                         [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
        std::array<std::vector<lc::PresetData>, 3> groups;
        for (auto& patch : presets) {
            const auto index = patch.params.flag(lc::ParamId::padMode)          ? 0u
                               : patch.params.choice(lc::ParamId::gesture) == 0 ? 1u
                                                                                : 2u;
            groups[index].push_back(std::move(patch));
        }
        presets.clear();
        for (std::size_t i = 0; i < std::max({groups[0].size(), groups[1].size(), groups[2].size()}); ++i)
            for (auto& group : groups)
                if (i < group.size())
                    presets.push_back(std::move(group[i]));
        for (auto& preset : presets)
            preset.params = settled(preset.params);
        return presets;
    }();
    return bank;
}

void Presets::scan() {
    const bool user = currentIndex_ >= factoryCount_;
    const auto category = selected_ ? presets_[static_cast<std::size_t>(currentIndex_)].category : std::string{};
    presets_ = factoryPresets();
    factoryCount_ = static_cast<int>(presets_.size());
    hba::host::appendUserPresets(presets_, userDirectory(), hba::host::earlierUserPresetDirectory("Livecut Redux"),
                                 parseUser, kUserCategory);
    // As the host will hold them, so a preset's values are the values it plays.
    for (auto preset = presets_.begin() + factoryCount_; preset != presets_.end(); ++preset)
        preset->params = settled(preset->params);
    libraryScan.changed();
    if (selected_) {
        const auto boundary = presets_.begin() + factoryCount_;
        const auto end = user ? presets_.end() : boundary;
        const auto match = std::find_if(user ? boundary : presets_.begin(), end, [&](const auto& preset) {
            return preset.name == currentName_ && preset.category == category;
        });
        if (match != end) {
            currentIndex_ = static_cast<int>(match - presets_.begin());
            return;
        }
    }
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

void Presets::syncIndexFromName() {
    selected_ = false;
    currentIndex_ = indexOf(currentName_);
}

void Presets::setCurrentName(std::string name) {
    if (currentName_ != name) {
        currentName_ = std::move(name);
        syncIndexFromName();
    }
    state_.state.setProperty(kPresetName, juce::String::fromUTF8(currentName_.c_str()), nullptr);
}

void Presets::selectPreset(const std::string& name, int index) {
    currentName_ = name;
    currentIndex_ = index;
    selected_ = index >= 0 && index < std::ssize(presets_);
    using Origin = hba::host::PresetSelection::Origin;
    selection.publish(state_.state, kPresetName, juce::String::fromUTF8(currentName_.c_str()),
                      index >= 0 && index < factoryCount_ ? Origin::factory : Origin::user);
}

void Presets::apply(const lc::PresetData& data) {
    applyValues(data);
    setCurrentName(data.name);
}

void Presets::applyValues(const lc::PresetData& data) {
    for (const auto& spec : lc::kParamSpecs) {
        if (!lc::presetCarries(spec.id))
            continue;
        if (auto* p = state_.getParameter(hba::host::toJuce(spec.key)))
            p->setValueNotifyingHost(p->convertTo0to1(data.params.real(spec.id)));
    }
    curves_.setAll(data.curves);
    routes_.setRoutes(data.routes);
    routes_.setMacroNames(data.macroNames);
}

void Presets::load(int index) {
    if (presets_.empty())
        return;
    const int clamped = std::clamp(index, 0, static_cast<int>(presets_.size()) - 1);
    // A copy: a rescan while it applies must not pull it from under us.
    const auto preset = presets_[static_cast<std::size_t>(clamped)];
    applyValues(preset);
    selectPreset(preset.name, clamped);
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
        if (const hba::host::ParameterReadout read(state_, hba::host::toJuce(spec.key)); read.valid())
            data.params.set(spec.id, read.value(spec.def));
    data.curves = curves_.all();
    data.routes = routes_.routes();
    data.macroNames = routes_.macroNames();
    return data;
}

hba::host::PresetSaveResult Presets::save(const std::string& name, bool replace) {
    const auto data = capture(hba::host::trimPresetName(name));
    auto result = hba::host::writeUserPreset(userDirectory(), data.name, lc::serialisePresetJson(data), replace);
    if (!result)
        return result;
    userPresetWritten(data.name, data.category);
    return result;
}

void Presets::userPresetWritten(const std::string& name, const std::string& category) {
    scan();
    const auto row = std::find_if(presets_.begin() + factoryCount_, presets_.end(),
                                  [&](const auto& p) { return p.name == name && p.category == category; });
    selectPreset(name, row == presets_.end() ? -1 : static_cast<int>(row - presets_.begin()));
}

void Presets::reloadFromState() {
    currentName_ =
        state_.state.hasProperty(kPresetName)
            ? hba::host::presetNameNow(presets_, state_.state.getProperty(kPresetName).toString().toStdString(),
                                       lc::kRenamedPresets)
            : std::string{};
    syncIndexFromName();
}

} // namespace livecut
