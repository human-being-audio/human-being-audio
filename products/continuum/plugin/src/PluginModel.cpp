// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/host/external_file_drag.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace cn {

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i)
        params_[i] = processor_.state.getParameter(std::string(kParams[i].key));
    refreshVisuals();
}

PluginModel::~PluginModel() { *alive_ = false; }

PluginProcessor::HistorySnapshot PluginModel::captureSnapshot() const {
    PluginProcessor::HistorySnapshot s{};
    for (std::size_t i = 0; i < kParamCount; ++i)
        s.params[i] = get(static_cast<ParamId>(i));
    s.curves = processor_.curves.all();
    s.routes = processor_.matrix.routes();
    s.macroNames = processor_.matrix.macroNames();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const PluginProcessor::HistorySnapshot& snap) {
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (auto* p = params_[i])
            p->setValueNotifyingHost(p->convertTo0to1(snap.params[i]));
    }
    processor_.curves.setAll(snap.curves);
    processor_.matrix.setRoutes(snap.routes);
    processor_.matrix.setMacroNames(snap.macroNames);
    processor_.presets.setCurrentName(snap.presetName);
}

void PluginModel::recordUndo(std::uint64_t tag) {
    if (tag == 0)
        processor_.history.push(captureSnapshot());
    else
        processor_.history.pushCoalesced(captureSnapshot(), tag,
                                         static_cast<std::int64_t>(juce::Time::getMillisecondCounter()));
}

float PluginModel::get(ParamId id) const {
    const auto idx = static_cast<std::size_t>(id);
    if (idx >= kParamCount || params_[idx] == nullptr)
        return spec(id).def;
    return params_[idx]->convertFrom0to1(params_[idx]->getValue());
}

void PluginModel::begin(ParamId id) {
    recordUndo();
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    recordUndo(hba::studio::parameterTag(static_cast<int>(id)));
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginJoined(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::set(ParamId id, float real) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->setValueNotifyingHost(p->convertTo0to1(clampToRange(spec(id), real)));
    processor_.exporter.invalidate();
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
    processor_.history.dropIfUnchanged(captureSnapshot());
}

ModRoute PluginModel::modRoute(int slot) const {
    const auto all = processor_.matrix.routes();
    return (slot >= 0 && slot < kModSlotCount) ? all[static_cast<std::size_t>(slot)] : ModRoute{};
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    auto all = processor_.matrix.routes();
    all[static_cast<std::size_t>(slot)] = route;
    processor_.matrix.setRoutes(all);
    processor_.exporter.invalidate();
}

void PluginModel::beginMatrixEdit() { recordUndo(); }

Curve PluginModel::modCurve(int mod) const { return processor_.curves.get(std::clamp(mod, 0, kModCount - 1)); }

void PluginModel::setModCurve(int mod, const Curve& curve) {
    processor_.curves.set(std::clamp(mod, 0, kModCount - 1), curve);
    processor_.exporter.invalidate();
}

void PluginModel::refreshVisuals() {
    if (processor_.hasLiveTelemetry()) {
        lastTel_ = processor_.readTelemetry();
        float pL = lastTel_.peakL;
        float pR = lastTel_.peakR;
        float grDb = lastTel_.gainReductionDb;
        processor_.consumeMeterPeaks(pL, pR, grDb);
        visuals_.peakDbLeft = hba::ui::linearToDb(pL);
        visuals_.peakDbRight = hba::ui::linearToDb(pR);
        visuals_.rms = lastTel_.rms;
        visuals_.gainReductionDb = grDb;
        visuals_.sounding = lastTel_.sounding;
        visuals_.bpm = lastTel_.bpm;
        visuals_.sampleRate = lastTel_.sampleRate;
        visuals_.fftSize = lastTel_.fftSize;
        visuals_.latencySamples = lastTel_.latencySamples;
        visuals_.specIn = lastTel_.specIn;
        visuals_.specTarget = lastTel_.specTarget;
        visuals_.specOut = lastTel_.specOut;
        visuals_.arcs = lastTel_.arcs;
        visuals_.arcCount = lastTel_.arcCount;
        visuals_.corpusManualX = lastTel_.corpusManualX;
        visuals_.corpusManualY = lastTel_.corpusManualY;
        visuals_.corpusTrackedX = lastTel_.corpusTrackedX;
        visuals_.corpusTrackedY = lastTel_.corpusTrackedY;
        visuals_.corpusEffX = lastTel_.corpusEffX;
        visuals_.corpusEffY = lastTel_.corpusEffY;
        visuals_.cellWeights = lastTel_.cellWeights;
        visuals_.kernelWave = lastTel_.kernelWave;
        visuals_.kernelMag = lastTel_.kernelMag;
        visuals_.hasSculpt = lastTel_.hasSculpt;
        visuals_.playheadNorm = lastTel_.playheadNorm;
        visuals_.captureFillNorm = lastTel_.captureFillNorm;
        visuals_.phraseMs = lastTel_.phraseMs;
        visuals_.sculptFftSize = lastTel_.sculptFftSize;
        visuals_.subCorr = lastTel_.subCorr;
        visuals_.subEnergy = lastTel_.subEnergy;
        visuals_.transientActivity = lastTel_.transientActivity;
        visuals_.envFollow = lastTel_.envFollow;
        visuals_.centroidFollow = lastTel_.centroidFollow;
        visuals_.fluxFollow = lastTel_.fluxFollow;
        visuals_.modPhases = lastTel_.modPhases;
        visuals_.sourceValues = lastTel_.sourceValues;
        visuals_.playedDests = lastTel_.playedDests;

        const auto routes = processor_.matrix.routes();
        for (int s = 0; s < kModSlotCount; ++s) {
            const auto& r = routes[static_cast<std::size_t>(s)];
            if (r.active()) {
                const double raw = static_cast<double>(lastTel_.sourceValues[static_cast<std::size_t>(r.source)]);
                visuals_.routeLevels[static_cast<std::size_t>(s)] =
                    static_cast<float>(hba::dsp::mapSource(r.map, raw, modSourceInfo(r.source).bipolar) * r.amount);
            } else {
                visuals_.routeLevels[static_cast<std::size_t>(s)] = 0.0f;
            }
        }
    } else {
        visuals_.sampleRate = processor_.currentSampleRate();
        visuals_.bpm = processor_.currentBpm();
        visuals_.fftSize = fftSizeFor(processor_.currentParams());
        visuals_.latencySamples = processor_.getLatencySamples();
        visuals_.sounding = false;
        visuals_.peakDbLeft = -100.0f;
        visuals_.peakDbRight = -100.0f;
    }
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const Preset* p = processor_.presets.at(index);
    if (p == nullptr)
        return false;
    Preset copy = *p;
    key = static_cast<std::uint64_t>(std::hash<std::string>{}(copy.name + "|" + copy.category));
    job = [copy = std::move(copy)]() -> std::array<float, 24> {
        std::array<float, 24> print{};
        std::vector<float> outL, outR;
        const auto stem =
            copy.category == "Corpus" || copy.category == "Sculpt" ? AuditionLoop::drumBreak : AuditionLoop::neuroBass;
        if (!Engine::renderOffline(copy.params, copy.routes, copy.curves, 24000.0, 172.0, 1, nullptr, nullptr, 0,
                                   nullptr, nullptr, 0, nullptr, nullptr, outL, outR, stem))
            return print;
        const int n = static_cast<int>(outL.size());
        if (n < 24)
            return print;
        float maxV = 1.0e-5f;
        for (int b = 0; b < 24; ++b) {
            const int a0 = (b * n) / 24;
            const int a1 = std::max(a0 + 1, ((b + 1) * n) / 24);
            double acc = 0.0;
            for (int i = a0; i < a1; ++i)
                acc += static_cast<double>(outL[static_cast<std::size_t>(i)]) * outL[static_cast<std::size_t>(i)] +
                       static_cast<double>(outR[static_cast<std::size_t>(i)]) * outR[static_cast<std::size_t>(i)];
            print[static_cast<std::size_t>(b)] =
                static_cast<float>(std::sqrt(acc / static_cast<double>(2 * (a1 - a0))));
            maxV = std::max(maxV, print[static_cast<std::size_t>(b)]);
        }
        for (float& v : print)
            v = std::clamp(v / maxV, 0.05f, 1.0f);
        return print;
    };
    return true;
}

std::string PluginModel::macroName(int k) const {
    const auto names = processor_.matrix.macroNames();
    return names[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))];
}

void PluginModel::setMacroName(int k, const std::string& name) {
    recordUndo();
    auto names = processor_.matrix.macroNames();
    names[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))] = name;
    processor_.matrix.setMacroNames(names);
}

void PluginModel::loadPreset(int index) {
    recordUndo();
    processor_.presets.load(index);
    processor_.exporter.invalidate();
}

void PluginModel::stepPreset(int delta) {
    recordUndo();
    processor_.presets.step(delta);
    processor_.exporter.invalidate();
}

void PluginModel::savePreset() {
    if (saveDialog_ != nullptr)
        return;
    saveDialog_ = std::make_unique<juce::AlertWindow>(
        "Save User Preset", "Enter a name for this Continuum preset:", juce::MessageBoxIconType::NoIcon);
    saveDialog_->addTextEditor("name", juce::String(processor_.presets.currentName()), "Name:");
    saveDialog_->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    saveDialog_->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    auto alive = alive_;
    auto* rawDialog = saveDialog_.get();
    saveDialog_->enterModalState(true, juce::ModalCallbackFunction::create([this, alive, rawDialog](int res) {
                                     if (!*alive)
                                         return;
                                     if (res == 1 && saveDialog_.get() == rawDialog)
                                         processor_.presets.save(saveDialog_->getTextEditorContents("name"));
                                     if (saveDialog_.get() == rawDialog)
                                         saveDialog_.reset();
                                 }));
}

void PluginModel::toggleAB() {
    const auto restored = processor_.history.toggleAB(captureSnapshot());
    applySnapshot(restored);
    processor_.exporter.invalidate();
}

void PluginModel::copyAB() { processor_.history.copyActiveToOther(captureSnapshot()); }

void PluginModel::undo() {
    if (auto prev = processor_.history.undo(captureSnapshot())) {
        applySnapshot(*prev);
        processor_.exporter.invalidate();
    }
}

void PluginModel::redo() {
    if (auto next = processor_.history.redo(captureSnapshot())) {
        applySnapshot(*next);
        processor_.exporter.invalidate();
    }
}

std::string PluginModel::corpusLabel() const {
    if (processor_.sculptStore.hasUserCorpus())
        return processor_.sculptStore.userCorpusLabel();
    const int idx = std::clamp(static_cast<int>(std::lround(get(ParamId::corpusWorld))), 0,
                               static_cast<int>(kCorpusWorldChoices.size()) - 1);
    return std::string(kCorpusWorldChoices[static_cast<std::size_t>(idx)]);
}

void PluginModel::browseAudioFile() {
    // Capture &processor_ directly (never PluginModel* this!) because SculptStore outlives PluginEditor/PluginModel!
    auto* proc = &processor_;
    processor_.sculptStore.browseAudioFileAsync([proc](const juce::File& f) { proc->loadAudioFile(f); });
}

bool PluginModel::loadAudioFile(const juce::File& file) { return processor_.loadAudioFile(file); }

void PluginModel::bounceExport() {
    ExportRequest req;
    req.params = processor_.currentParams();
    req.routes = processor_.matrix.routes();
    req.curves = processor_.curves.all();
    req.sampleRate = processor_.currentSampleRate();
    req.bpm = processor_.currentBpm();
    req.bars = captureBarsCount(req.params);
    req.sculpt = processor_.sculptStore.currentSculpt();
    req.userCorpus = processor_.sculptStore.currentUserCorpus();
    processor_.exporter.start(req, juce::String(processor_.presets.currentName()));
}

void PluginModel::dragExportedFile() {
    const auto file = processor_.exporter.readyFile();
    if (file.existsAsFile())
        hba::host::dragExternalFile(file, dragSource_);
    else
        bounceExport();
}

} // namespace cn
