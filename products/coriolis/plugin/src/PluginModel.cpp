// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include "../../tools/test_signal.h"

#include <hba/host/mutate_amount.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace co {

namespace {
bool inHistory(ParamId id) { return id != ParamId::mixLock; }

std::int64_t nowMs() { return static_cast<std::int64_t>(juce::Time::currentTimeMillis()); }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        params_[i] = processor_.state.getParameter(toJuce(kParams[i].key));
        jassert(params_[i] != nullptr);
    }
    readMatrix();
    refreshVisuals();
}

PluginModel::~PluginModel() = default;

float PluginModel::get(ParamId id) const {
    const auto* p = params_[static_cast<std::size_t>(id)];
    return p != nullptr ? p->convertFrom0to1(p->getValue()) : spec(id).def;
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && inHistory(id)) {
        processor_.history.push(captureSnapshot());
        gesturePushedHistory_ = true;
    }
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && inHistory(id)) {
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id), nowMs());
        gesturePushedHistory_ = true;
    }
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginJoined(ParamId id) {
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::set(ParamId id, float real) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->setValueNotifyingHost(p->convertTo0to1(clampValue(spec(id), real)));
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
    if (gestureDepth_ > 0)
        --gestureDepth_;
    if (gestureDepth_ == 0 && gesturePushedHistory_) {
        gesturePushedHistory_ = false;
        dropIfUnchanged();
    }
}

void PluginModel::readMatrix() {
    routesRevision_ = processor_.modulation.revision();
    routes_ = processor_.routes();
    names_ = processor_.macroNames();
}

void PluginModel::refreshVisuals() {
    if (processor_.modulation.revision() != routesRevision_)
        readMatrix();
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));
    invalidateRest();
}

ModRoute PluginModel::modRoute(int slot) const {
    return slot >= 0 && slot < kModSlotCount ? routes_[static_cast<std::size_t>(slot)] : ModRoute{};
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    routes_ = processor_.routes();
    if (routes_[static_cast<std::size_t>(slot)] == route)
        return;
    routes_[static_cast<std::size_t>(slot)] = route;
    processor_.setRoutes(routes_);
    routesRevision_ = processor_.modulation.revision();
}

std::string PluginModel::macroName(int k) const {
    return k >= 0 && k < kMacroCount ? names_[static_cast<std::size_t>(k)] : std::string{};
}

void PluginModel::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= kMacroCount)
        return;
    auto names = processor_.macroNames();
    if (names[static_cast<std::size_t>(k)] == name)
        return;
    recordUndoBoundary();
    names[static_cast<std::size_t>(k)] = name;
    processor_.setMacroNames(names);
    names_ = names;
    routesRevision_ = processor_.modulation.revision();
}

hba::dsp::Curve PluginModel::modCurve(int mod) const {
    return processor_.curves.get(std::clamp(mod, 0, kModCount - 1));
}

void PluginModel::setModCurve(int mod, const hba::dsp::Curve& curve) {
    if (mod < 0 || mod >= kModCount)
        return;
    processor_.curves.set(mod, curve);
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset preset = all[static_cast<std::size_t>(index)];
    key = std::hash<std::string>{}(serialisePreset(preset));
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 94;
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        const auto audio = tools::testSignal(tools::Source::mix, kBlock * kBlocks, kRate, 172.0);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = audio[i * 2];
            right[i] = audio[i * 2 + 1];
        }
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(preset.params, Transport{172.0, ppq, true}, left.data() + at, right.data() + at, kBlock);
            ppq += 172.0 / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}

std::vector<ui::PresetInfo> PluginModel::presets() const {
    std::vector<ui::PresetInfo> result;
    for (const auto& preset : processor_.presets.all())
        result.push_back({preset.name, preset.category});
    return result;
}

void PluginModel::loadPreset(int index) {
    if (index < 0 || index >= static_cast<int>(processor_.presets.all().size()))
        return;
    recordUndoBoundary();
    processor_.presets.load(index);
    readMatrix();
    dropIfUnchanged();
}

void PluginModel::stepPreset(int delta) {
    if (delta == 0 || processor_.presets.all().empty())
        return;
    recordUndoBoundary();
    processor_.presets.step(delta);
    readMatrix();
    dropIfUnchanged();
}

void PluginModel::savePreset() {
    saveDialog_.open(processor_.presets.currentName(),
                     [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); });
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (!inHistory(static_cast<ParamId>(i)))
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParams[i].def;
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.routes();
    s.macroNames = processor_.macroNames();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (!inHistory(static_cast<ParamId>(i)) || params_[i] == nullptr)
            continue;
        const float next = params_[i]->convertTo0to1(snapshot.params[i]);
        if (std::abs(params_[i]->getValue() - next) > 1.0e-6f)
            params_[i]->setValueNotifyingHost(next);
    }
    if (processor_.curves.all() != snapshot.curves)
        processor_.curves.setAll(snapshot.curves);
    if (processor_.routes() != snapshot.routes)
        processor_.setRoutes(snapshot.routes);
    if (processor_.macroNames() != snapshot.macroNames)
        processor_.setMacroNames(snapshot.macroNames);
    if (!snapshot.presetName.empty() && processor_.presets.currentName() != snapshot.presetName)
        processor_.presets.setCurrentName(snapshot.presetName);
    readMatrix();
    applyingSnapshot_ = false;
}

void PluginModel::recordUndoBoundary() {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
}

void PluginModel::dropIfUnchanged() {
    if (!applyingSnapshot_)
        processor_.history.dropIfUnchanged(captureSnapshot());
}

void PluginModel::undo() {
    if (const auto target = processor_.history.undo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::redo() {
    if (const auto target = processor_.history.redo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::toggleAB() { applySnapshot(processor_.history.toggleAB(captureSnapshot())); }

void PluginModel::copyAB() { processor_.history.copyActiveToOther(captureSnapshot()); }

float PluginModel::mutateAmount() const { return hba::host::sessionMutateAmount(processor_.state.state); }

void PluginModel::setMutateAmount(float amount) { hba::host::setSessionMutateAmount(processor_.state.state, amount); }

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 256, kBlocks = 48;
    Params params = processor_.currentParams();
    for (int i = 0; i < kParamCount && static_cast<std::size_t>(i) < values.size(); ++i)
        params.set(static_cast<ParamId>(i), values[static_cast<std::size_t>(i)]);
    auto engine = std::make_unique<Engine>();
    engine->prepare(kRate, kBlock);
    engine->setRoutes(processor_.routes());
    engine->setModCurves(processor_.curves.all());
    const auto audio = tools::testSignal(tools::Source::mix, kBlock * kBlocks, kRate, 172.0);
    std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = audio[i * 2];
        right[i] = audio[i * 2 + 1];
    }
    double ppq = 0.0;
    for (int b = 0; b < kBlocks; ++b) {
        const auto at = static_cast<std::size_t>(b * kBlock);
        engine->process(params, Transport{172.0, ppq, true}, left.data() + at, right.data() + at, kBlock);
        ppq += 172.0 / 60.0 * kBlock / kRate;
    }
    return hba::core::measureLevel(left, right, kRate);
}

} // namespace co
