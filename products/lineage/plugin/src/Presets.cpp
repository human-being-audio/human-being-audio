// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include "LineagePresetsData.h"

#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace ln {

namespace {
const juce::Identifier kPresetProp{"LineagePresetName"};

int categoryOrder(const std::string& cat) {
    static constexpr std::array<std::string_view, 6> kOrder{"Strata", "Reese", "Neuro", "Virus", "Halftime", "Sub"};
    return static_cast<int>(std::find(kOrder.begin(), kOrder.end(), cat) - kOrder.begin());
}
} // namespace

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Lineage", "Presets"); }

Presets::Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, Matrix& matrix, AutoPrintFn onAutoPrint,
                 PrintMetaFn printMeta)
    : state_(state), curves_(curves), matrix_(matrix), onAutoPrint_(std::move(onAutoPrint)),
      printMeta_(std::move(printMeta)) {
    scanPresets();
    if (!presets_.empty())
        applyPreset(presets_[0], 0);
}

Presets::~Presets() = default;

void Presets::scanPresets() {
    presets_ = hba::host::scanFactoryPresets<Preset>(
        LineagePresetsData::namedResourceList, LineagePresetsData::originalFilenames,
        LineagePresetsData::namedResourceListSize, LineagePresetsData::getNamedResource, parsePreset, categoryOrder,
        true);
    hba::host::appendUserPresets(presets_, userDirectory(), parsePreset, "User", false);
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
    currentName_ = std::move(name);
    syncIndexFromName();
    state_.state.setProperty(kPresetProp, juce::String(currentName_), nullptr);
}

void Presets::applyPreset(const Preset& data, int index) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::padTouch || id == ParamId::padHold)
            continue;
        if (auto* p = state_.getParameter(std::string(kParams[i].key)))
            p->setValueNotifyingHost(p->convertTo0to1(data.params[id]));
    }
    curves_.setAll(data.curves);
    matrix_.setRoutes(data.routes);
    matrix_.setMacroNames(data.macroNames);
    currentIndex_ = index;
    setCurrentName(data.name);

    if (onAutoPrint_) {
        const bool wantPrint = data.autoPrint || data.params[ParamId::genMix] > 0.01f;
        onAutoPrint_(data.params, data.routes, data.curves, wantPrint, data.printRoot, data.printStacks);
    }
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

bool Presets::save(const juce::String& name) {
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;

    Preset data;
    data.name = trimmed.toStdString();
    data.category = "User";
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (auto* p = state_.getParameter(std::string(kParams[i].key)))
            data.params[static_cast<ParamId>(i)] = p->convertFrom0to1(p->getValue());
    }
    data.curves = curves_.all();
    data.routes = matrix_.routes();
    data.macroNames = matrix_.macroNames();
    data.autoPrint = data.params[ParamId::genMix] > 0.01f;
    if (printMeta_)
        printMeta_(data.printRoot, data.printStacks);

    const auto dir = userDirectory();
    if (!dir.createDirectory())
        return false;
    const auto file = dir.getChildFile(juce::File::createLegalFileName(trimmed) + ".json");
    if (!file.replaceWithText(juce::String(serialisePreset(data))))
        return false;

    scanPresets();
    setCurrentName(data.name);
    return true;
}

void Presets::reloadFromState() {
    if (state_.state.hasProperty(kPresetProp))
        currentName_ = state_.state.getProperty(kPresetProp).toString().toStdString();
    else
        currentName_.clear();
    syncIndexFromName();
}

} // namespace ln
