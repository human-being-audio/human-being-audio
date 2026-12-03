// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/host/external_file_drag.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <vector>

namespace ln {

namespace {
std::int64_t nowMs() { return static_cast<std::int64_t>(juce::Time::currentTimeMillis()); }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    readMatrix();
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        parameters_[i] = processor_.state.getParameter(std::string(kParams[i].key));
        jassert(parameters_[i] != nullptr);
    }
}

PluginModel::~PluginModel() {
    *alive_ = false;
    if (saveDialog_)
        saveDialog_->exitModalState(0);
}

float PluginModel::get(ParamId id) const {
    const auto* p = parameters_[static_cast<std::size_t>(id)];
    return p->convertFrom0to1(p->getValue());
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality && id != ParamId::padTouch) {
        processor_.history.push(captureSnapshot());
        gesturePushedHistory_ = true;
    }
    ++gestureDepth_;
    parameters_[static_cast<std::size_t>(id)]->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality && id != ParamId::padTouch) {
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id), nowMs());
        gesturePushedHistory_ = true;
    }
    ++gestureDepth_;
    parameters_[static_cast<std::size_t>(id)]->beginChangeGesture();
}

void PluginModel::beginJoined(ParamId id) {
    ++gestureDepth_;
    parameters_[static_cast<std::size_t>(id)]->beginChangeGesture();
}

void PluginModel::recordUndoBoundary() {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
}

void PluginModel::set(ParamId id, float real) {
    auto* p = parameters_[static_cast<std::size_t>(id)];
    p->setValueNotifyingHost(p->convertTo0to1(clampToRange(spec(id), real)));
}

void PluginModel::end(ParamId id) {
    parameters_[static_cast<std::size_t>(id)]->endChangeGesture();
    if (gestureDepth_ > 0)
        --gestureDepth_;
    if (gestureDepth_ == 0 && gesturePushedHistory_) {
        gesturePushedHistory_ = false;
        if (!applyingSnapshot_)
            processor_.history.dropIfUnchanged(captureSnapshot());
    }
}

void PluginModel::readMatrix() {
    routes_ = processor_.routes();
    names_ = processor_.macroNames();
    lastMatrixRev_ = processor_.matrix.revision();
}

void PluginModel::refreshVisuals() {
    if (processor_.matrix.revision() != lastMatrixRev_)
        readMatrix();
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));

    const auto printRev = processor_.printStore.revision();
    if (printRev != lastPrintRev_) {
        lastPrintRev_ = printRev;
        const auto snap = processor_.printStore.snapshot();
        peaks_ = snap.audio ? snap.audio->peaks : std::array<float, PrintBuffer::kWaveformPoints>{};
        cachedHasPrint_ = snap.audio != nullptr;
        cachedPrintGen_ = snap.audio ? snap.audio->generation : 0;
        cachedPrintRoot_ = snap.audio ? snap.audio->rootMidiNote : 29;
    }
    visuals_.hasPrint = cachedHasPrint_;
    visuals_.generation = cachedPrintGen_;
    visuals_.printRootMidi = cachedPrintRoot_;
    if (!cachedHasPrint_) {
        visuals_.loopStartNorm = 0.0f;
        visuals_.loopEndNorm = 1.0f;
        visuals_.playheadNorm = 0.0f;
        visuals_.activeGrainCount = 0;
    }
    if (!processor_.analysis.hasLiveTelemetry()) {
        for (std::size_t i = 0; i < kParams.size(); ++i)
            visuals_.mod.effective[i] = parameters_[i]->convertFrom0to1(parameters_[i]->getValue());
        visuals_.sampleRate = processor_.currentSampleRate();
        const int qIdx = std::clamp(static_cast<int>(std::lround(get(ParamId::quality))), 0,
                                    static_cast<int>(kQualityFactors.size()) - 1);
        visuals_.oversampling = kQualityFactors[static_cast<std::size_t>(qIdx)];
    }
}

Curve PluginModel::modCurve(int mod) const { return processor_.curves.get(mod); }

void PluginModel::setModCurve(int mod, const Curve& curve) {
    if (mod < 0 || mod >= kModCount)
        return;
    processor_.curves.set(mod, curve);
    processor_.resampler.invalidate();
}

ModRoute PluginModel::modRoute(int slot) const {
    return slot >= 0 && slot < kModSlotCount ? routes_[static_cast<std::size_t>(slot)] : ModRoute{};
}

void PluginModel::beginMatrixEdit() { recordUndoBoundary(); }

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    routes_ = processor_.routes();
    if (routes_[static_cast<std::size_t>(slot)] == route)
        return;
    routes_[static_cast<std::size_t>(slot)] = route;
    processor_.setRoutes(routes_);
    lastMatrixRev_ = processor_.matrix.revision();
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
    lastMatrixRev_ = processor_.matrix.revision();
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset& preset = all[static_cast<std::size_t>(index)];
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](const void* data, std::size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i)
            h = (h ^ bytes[i]) * 1099598103934665603ull;
    };
    mix(preset.params.values.data(), sizeof(float) * preset.params.values.size());
    mix(&preset.autoPrint, sizeof preset.autoPrint);
    mix(&preset.printRoot, sizeof preset.printRoot);
    mix(&preset.printStacks, sizeof preset.printStacks);
    for (const auto& r : preset.routes) {
        const int src = static_cast<int>(r.source), dest = static_cast<int>(r.dest);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&r.amount, sizeof r.amount);
        const int mn = std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints);
        mix(&mn, sizeof mn);
        for (int i = 0; i < mn; ++i) {
            const auto& pt = r.map.points[static_cast<std::size_t>(i)];
            const auto seg = static_cast<std::uint8_t>(pt.segment);
            mix(&pt.x, sizeof pt.x);
            mix(&pt.y, sizeof pt.y);
            mix(&pt.tension, sizeof pt.tension);
            mix(&seg, sizeof seg);
        }
    }
    for (const auto& c : preset.curves) {
        const int n = std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints);
        mix(&n, sizeof n);
        for (int i = 0; i < n; ++i) {
            const auto& pt = c.points[static_cast<std::size_t>(i)];
            const auto seg = static_cast<std::uint8_t>(pt.segment);
            mix(&pt.x, sizeof pt.x);
            mix(&pt.y, sizeof pt.y);
            mix(&pt.tension, sizeof pt.tension);
            mix(&seg, sizeof seg);
        }
    }
    key = h;
    job = [preset] {
        constexpr double kSr = 48000.0;
        PrintBuffer printed;
        const PrintBuffer* printPtr = nullptr;
        if (preset.autoPrint || preset.params[ParamId::genMix] > 0.01f) {
            printed = Engine::renderPrint(preset.params, preset.routes, preset.curves, kSr, 172.0, preset.printRoot);
            for (int s = 0; s < preset.printStacks && printed.valid(); ++s)
                printed = Engine::renderPrint(preset.params, preset.routes, preset.curves, kSr, 172.0, preset.printRoot,
                                              &printed, true);
            printPtr = &printed;
        }
        std::vector<float> left, right;
        Engine::renderOffline(preset.params, preset.routes, preset.curves, kSr, 172.0, 29, 1, printPtr, left, right, 2);
        return hba::kit::measurePrint(left, right, kSr);
    };
    return true;
}

void PluginModel::loadPreset(int index) {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
    processor_.presets.load(index);
    processor_.resampler.invalidate();
    readMatrix();
}

void PluginModel::stepPreset(int delta) {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
    processor_.presets.step(delta);
    processor_.resampler.invalidate();
    readMatrix();
}

void PluginModel::savePreset() {
    if (saveDialog_) {
        saveDialog_->exitModalState(0);
        saveDialog_.reset();
    }
    saveDialog_ = std::make_unique<juce::AlertWindow>("Save preset", juce::String(), juce::MessageBoxIconType::NoIcon,
                                                      dragSource_);
    saveDialog_->addTextEditor("name", juce::String(processor_.presets.currentName()));
    saveDialog_->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    saveDialog_->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    auto* dialog = saveDialog_.get();
    std::weak_ptr<bool> guard = alive_;
    saveDialog_->enterModalState(true, juce::ModalCallbackFunction::create([this, guard, dialog](int result) {
                                     const auto alive = guard.lock();
                                     if (!alive || !*alive)
                                         return;
                                     if (result == 1 && saveDialog_.get() == dialog)
                                         processor_.presets.save(dialog->getTextEditorContents("name"));
                                     if (saveDialog_.get() == dialog)
                                         saveDialog_.reset();
                                 }));
}

void PluginModel::triggerPrint(bool stackGeneration) {
    recordUndoBoundary();
    processor_.triggerPrint(stackGeneration);
    processor_.resampler.invalidate();
}

void PluginModel::stepBackPrint() {
    if (!processor_.printStore.canStepBack())
        return;
    recordUndoBoundary();
    processor_.printStore.stepBack();
    processor_.resampler.invalidate();
}

void PluginModel::clearPrint() {
    if (!processor_.printStore.hasClearablePrint() && processor_.printStore.state() != ui::PrintState::printing)
        return;
    recordUndoBoundary();
    processor_.printStore.clear();
    processor_.resampler.invalidate();
}

void PluginModel::loadAudioFile() {
    const auto alive = alive_;
    processor_.printStore.browseAudioFileAsync([this, alive](const juce::File& file) {
        if (*alive)
            loadAudioFile(file);
    });
}

bool PluginModel::loadAudioFile(const juce::File& file) {
    const double sr = processor_.currentSampleRate();
    const auto before = captureSnapshot();
    if (!processor_.printStore.loadAudioFile(file, sr))
        return false;
    if (!applyingSnapshot_)
        processor_.history.push(before);
    if (get(ParamId::genMix) < 0.05f) {
        auto* p = parameters_[static_cast<std::size_t>(ParamId::genMix)];
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(0.85f));
        p->endChangeGesture();
    }
    processor_.resampler.invalidate();
    return true;
}

void PluginModel::resample() {
    const auto perf = processor_.lastPerformance();
    ExportRequest req;
    req.params = processor_.currentParams();
    req.routes = processor_.routes();
    req.curves = processor_.curves.all();
    req.printBuf = processor_.printStore.snapshot().audio;
    req.sampleRate = processor_.currentSampleRate();
    req.bpm = perf.bpm;
    req.note = perf.note;
    const int barIdx = std::clamp(req.params.choice(ParamId::printBars), 0, 2);
    req.bars = kPrintBarCounts[static_cast<std::size_t>(barIdx)];
    processor_.resampler.start(req, juce::String(processor_.presets.currentName()));
}

void PluginModel::dragResampledFile() {
    const auto file = processor_.resampler.file();
    if (dragSource_ == nullptr || !file.existsAsFile())
        return;
    hba::host::dragExternalFile(file, dragSource_);
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::padTouch)
            continue;
        s.params[i] = parameters_[i]->convertFrom0to1(parameters_[i]->getValue());
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.routes();
    s.macroNames = processor_.macroNames();
    s.presetName = processor_.presets.currentName();
    s.print = processor_.printStore.snapshot();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::padTouch)
            continue;
        const float nextNorm = parameters_[i]->convertTo0to1(snapshot.params[i]);
        if (std::abs(parameters_[i]->getValue() - nextNorm) > 1e-6f)
            parameters_[i]->setValueNotifyingHost(nextNorm);
    }
    if (processor_.curves.all() != snapshot.curves)
        processor_.curves.setAll(snapshot.curves);
    if (processor_.routes() != snapshot.routes)
        processor_.setRoutes(snapshot.routes);
    if (processor_.macroNames() != snapshot.macroNames)
        processor_.setMacroNames(snapshot.macroNames);
    if (processor_.presets.currentName() != snapshot.presetName)
        processor_.presets.setCurrentName(snapshot.presetName);
    if (processor_.printStore.state() == ui::PrintState::printing ||
        !(processor_.printStore.snapshot() == snapshot.print))
        processor_.printStore.restore(snapshot.print);
    processor_.resampler.invalidate();
    readMatrix();
    applyingSnapshot_ = false;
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

} // namespace ln
