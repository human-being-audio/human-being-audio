// SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginModel.h"

#include "OfflineRender.h"

#include <hba/host/external_file_drag.h>
#include <hba/host/parameters.h>
#include <hba/host/preset_bank.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>

namespace livecut {

namespace {
// Undo and A/B hold the sound, not the performance: Cut and Latch are never recorded, restored or compared.
bool inHistory(lc::ParamId id) { return !lc::isPerformanceParameter(id); }

std::int64_t nowMs() { return static_cast<std::int64_t>(juce::Time::currentTimeMillis()); }

// A well-mixed 32-bit hash (for a new seed that does not repeat the last).
std::uint32_t mix32(std::uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
} // namespace

PluginModel::PluginModel(LivecutAudioProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < lc::kParamCount; ++i) {
        params_[i] = processor_.getParameterState().getParameter(hba::host::toJuce(lc::kParamSpecs[i].key));
        jassert(params_[i] != nullptr);
    }
    readMatrix();
    *visuals_ = processor_.telemetry.read();
}

PluginModel::~PluginModel() {
    // An editor closed with Cut pressed lets go of it.
    processor_.setCutHeld(false);
}

float PluginModel::get(lc::ParamId id) const {
    const auto* p = params_[static_cast<std::size_t>(id)];
    return p != nullptr ? p->convertFrom0to1(p->getValue()) : lc::spec(id).def;
}

void PluginModel::begin(lc::ParamId id) {
    if (!applyingSnapshot_ && inHistory(id) && gestureDepth_ == 0 && matrixEditDepth_ == 0) {
        processor_.history.push(captureSnapshot());
        gesturePushedHistory_ = true;
        nudgeRun_.reset();
    }
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(lc::ParamId id) {
    if (!applyingSnapshot_ && inHistory(id) && gestureDepth_ == 0 && matrixEditDepth_ == 0) {
        // A burst of nudges on one control is one step: the first pushes it, the rest join it. Coalesced here, not
        // by History, so a burst that returns where it began (and so leaves no step) starts the next one afresh.
        const auto tag = hba::studio::parameterTag(id);
        const auto now = nowMs();
        const auto joins =
            nudgeRun_ && nudgeTag_ == tag && now >= nudgeMs_ && now - nudgeMs_ <= hba::studio::kCoalesceWindowMs;
        if (!joins) {
            nudgeRun_ = captureSnapshot();
            processor_.history.push(*nudgeRun_);
        }
        nudgeTag_ = tag;
        nudgeMs_ = now;
        gesturePushedHistory_ = true;
    }
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginJoined(lc::ParamId id) {
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::set(lc::ParamId id, float real) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->setValueNotifyingHost(p->convertTo0to1(lc::clampValue(lc::spec(id), real)));
}

void PluginModel::end(lc::ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
    if (gestureDepth_ > 0)
        --gestureDepth_;
    if (gestureDepth_ == 0 && gesturePushedHistory_) {
        gesturePushedHistory_ = false;
        if (nudgeRun_ && *nudgeRun_ == captureSnapshot())
            nudgeRun_.reset(); // back where the burst began: its step goes, and the next nudge starts a new one
        dropIfUnchanged();
    }
}

void PluginModel::setInGesture(lc::ParamId id, float real) {
    beginJoined(id);
    set(id, real);
    end(id);
}

void PluginModel::readMatrix() {
    // The revision first: the store writes the routes, then bumps it, so a write landing between these reads leaves
    // the new routes under the old revision (read again next frame), never old routes under the new one.
    routesRevision_ = processor_.modulation.revision();
    routes_ = processor_.routes();
    names_ = processor_.macroNames();
}

void PluginModel::refreshVisuals() {
    if (processor_.modulation.revision() != routesRevision_)
        readMatrix();
    *visuals_ = processor_.telemetry.read();
}

lc::ModRoute PluginModel::modRoute(int slot) const {
    return slot >= 0 && slot < lc::kModSlotCount ? routes_[static_cast<std::size_t>(slot)] : lc::ModRoute{};
}

void PluginModel::setModRoute(int slot, const lc::ModRoute& route) {
    if (slot < 0 || slot >= lc::kModSlotCount)
        return;
    routes_ = processor_.routes();
    if (routes_[static_cast<std::size_t>(slot)] == route)
        return;
    // Outside a matrix edit a route change is its own undo step.
    const auto own = matrixEditDepth_ == 0 && gestureDepth_ == 0;
    if (own)
        recordUndoBoundary();
    routes_[static_cast<std::size_t>(slot)] = route;
    processor_.setRoutes(routes_);
    routesRevision_ = processor_.modulation.revision();
}

void PluginModel::beginMatrixEdit() {
    if (matrixEditDepth_++ == 0 && gestureDepth_ == 0)
        recordUndoBoundary();
}

void PluginModel::endMatrixEdit() {
    if (matrixEditDepth_ == 0)
        return;
    if (--matrixEditDepth_ == 0 && gestureDepth_ == 0)
        dropIfUnchanged();
}

std::string PluginModel::macroName(int k) const {
    return k >= 0 && k < lc::kMacroCount ? names_[static_cast<std::size_t>(k)] : std::string{};
}

void PluginModel::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= lc::kMacroCount)
        return;
    auto names = processor_.macroNames();
    if (names[static_cast<std::size_t>(k)] == name)
        return;
    if (matrixEditDepth_ == 0 && gestureDepth_ == 0)
        recordUndoBoundary();
    names[static_cast<std::size_t>(k)] = name;
    processor_.setMacroNames(names);
    names_ = names;
    routesRevision_ = processor_.modulation.revision();
}

hba::dsp::Curve PluginModel::modCurve(int mod) const {
    return processor_.curves.get(std::clamp(mod, 0, lc::kModCount - 1));
}

void PluginModel::setModCurve(int mod, const hba::dsp::Curve& curve) {
    if (mod < 0 || mod >= lc::kModCount)
        return;
    processor_.curves.set(mod, curve);
}

void PluginModel::reseed() {
    // A new seed, never the one playing: every phrase cuts a new way. One undo step.
    const auto& s = lc::spec(lc::ParamId::seed);
    const auto span = static_cast<std::uint32_t>(s.max - s.min) + 1u;
    const auto current = static_cast<std::uint32_t>(std::lround(get(lc::ParamId::seed)));
    auto next = static_cast<std::uint32_t>(s.min) + mix32(current * 0x9e3779b9U ^ ++reseedCount_) % span;
    if (next == current)
        next = static_cast<std::uint32_t>(s.min) + (next - static_cast<std::uint32_t>(s.min) + 1u) % span;
    recordUndoBoundary();
    setInGesture(lc::ParamId::seed, static_cast<float>(next));
    dropIfUnchanged();
}

void PluginModel::dragKeptPhrase() {
    juce::File file;
    const auto dir = hba::host::studioUserDirectory("Livecut Redux", "Captures");
    const auto result = processor_.getCaptureService().prepareDragWav(
        juce::String::fromUTF8(processor_.presets.currentName().c_str()), dir, file);
    if (result.failed()) {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "WAV export failed",
                                               result.getErrorMessage() + "\nTry dragging the phrase again.");
        return;
    }
    if (dragSource_ == nullptr || !hba::host::dragExternalFile(file, dragSource_))
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Could not start the drag",
                                               "Drag the saved WAV from " + file.getFullPathName());
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const lc::PresetData preset = all[static_cast<std::size_t>(index)];
    key = presetKey(preset);
    // Two bars of the synthetic break at 172 BPM, cut by the preset (Live mode, Play: Always), measured whole.
    job = [preset] {
        constexpr double kRate = 48000.0;
        const auto out = renderPresetOffline(preset, kRate, 172.0, 2);
        return hba::kit::measurePrint(out.left, out.right, kRate);
    };
    return true;
}

std::vector<lc::ui::PresetEntry> PluginModel::presets() const {
    std::vector<lc::ui::PresetEntry> out;
    for (const auto& e : processor_.presets.entries())
        out.push_back({e.name, e.category});
    return out;
}

void PluginModel::loadPreset(int index) {
    // One undo step: everything the preset carries (a Studio or Spectral one asks for its stream at once).
    recordUndoBoundary();
    processor_.presets.load(index);
    processor_.applyRequestedMode();
    readMatrix();
    dropIfUnchanged();
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
    processor_.applyRequestedMode();
    readMatrix();
    dropIfUnchanged();
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < lc::kParamCount; ++i) {
        if (!inHistory(static_cast<lc::ParamId>(i)))
            continue;
        s.params[i] =
            params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : lc::kParamSpecs[i].def;
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.routes();
    s.macroNames = processor_.macroNames();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < lc::kParamCount; ++i) {
        if (!inHistory(static_cast<lc::ParamId>(i)) || params_[i] == nullptr)
            continue;
        const float next = params_[i]->convertTo0to1(snapshot.params[i]);
        if (std::abs(params_[i]->getValue() - next) > 1.0e-6f) {
            params_[i]->beginChangeGesture();
            params_[i]->setValueNotifyingHost(next);
            params_[i]->endChangeGesture();
        }
    }
    if (processor_.curves.all() != snapshot.curves)
        processor_.curves.setAll(snapshot.curves);
    if (processor_.routes() != snapshot.routes)
        processor_.setRoutes(snapshot.routes);
    if (processor_.macroNames() != snapshot.macroNames)
        processor_.setMacroNames(snapshot.macroNames);
    if (processor_.presets.currentName() != snapshot.presetName)
        processor_.presets.setCurrentName(snapshot.presetName);
    processor_.applyRequestedMode(); // undo, redo and A/B restore Studio and Spectral as a preset load does
    readMatrix();
    applyingSnapshot_ = false;
}

void PluginModel::recordUndoBoundary() {
    if (!applyingSnapshot_) {
        dropIfUnchanged(); // the step before, if it changed nothing (a curve edit has no end to drop it at)
        processor_.history.push(captureSnapshot());
        nudgeRun_.reset();
    }
}

void PluginModel::dropIfUnchanged() {
    if (!applyingSnapshot_)
        processor_.history.dropIfUnchanged(captureSnapshot());
}

void PluginModel::undo() {
    nudgeRun_.reset();
    dropIfUnchanged(); // a curve edit that changed nothing (a click on a point) leaves no step
    if (const auto target = processor_.history.undo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::redo() {
    nudgeRun_.reset();
    if (const auto target = processor_.history.redo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::toggleAB() {
    nudgeRun_.reset();
    applySnapshot(processor_.history.toggleAB(captureSnapshot()));
}

void PluginModel::copyAB() { processor_.history.copyActiveToOther(captureSnapshot()); }

} // namespace livecut
