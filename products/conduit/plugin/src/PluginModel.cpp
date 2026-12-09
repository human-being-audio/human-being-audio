// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/host/external_file_drag.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace cd {

namespace {
// Session/monitoring settings stay out of Undo and A/B so restoring sound never forces a Quality re-prepare.
bool inHistory(ParamId id) noexcept {
    return id != ParamId::quality && id != ParamId::auditionScene && id != ParamId::monitorTrigger;
}
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i)
        params_[i] = processor_.state.getParameter(std::string(kParams[i].key));
    readMatrix();
    refreshVisuals();
}

PluginModel::~PluginModel() = default;

void PluginModel::readMatrix() {
    routesRevision_ = processor_.matrix.revision();
    routes_ = processor_.matrix.routes();
    names_ = processor_.matrix.macroNames();
}

PluginProcessor::HistorySnapshot PluginModel::captureSnapshot() const {
    PluginProcessor::HistorySnapshot s{};
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (inHistory(id))
            s.params[i] = get(id);
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.matrix.routes();
    s.macroNames = processor_.matrix.macroNames();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const PluginProcessor::HistorySnapshot& snap) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (!inHistory(static_cast<ParamId>(i)) || params_[i] == nullptr)
            continue;
        const float next = params_[i]->convertTo0to1(snap.params[i]);
        if (std::abs(params_[i]->getValue() - next) > 1.0e-6f)
            params_[i]->setValueNotifyingHost(next);
    }
    if (processor_.curves.all() != snap.curves)
        processor_.curves.setAll(snap.curves);
    if (processor_.matrix.routes() != snap.routes)
        processor_.matrix.setRoutes(snap.routes);
    if (processor_.matrix.macroNames() != snap.macroNames)
        processor_.matrix.setMacroNames(snap.macroNames);
    if (!snap.presetName.empty() && processor_.presets.currentName() != snap.presetName)
        processor_.presets.setCurrentName(snap.presetName);
    readMatrix();
    applyingSnapshot_ = false;
}

void PluginModel::recordUndo(std::uint64_t tag) {
    if (applyingSnapshot_)
        return;
    if (tag == 0)
        processor_.history.push(captureSnapshot());
    else
        processor_.history.pushCoalesced(captureSnapshot(), tag,
                                         static_cast<std::int64_t>(juce::Time::currentTimeMillis()));
}

float PluginModel::get(ParamId id) const {
    const auto idx = static_cast<std::size_t>(id);
    if (idx >= kParamCount || params_[idx] == nullptr)
        return spec(id).def;
    return params_[idx]->convertFrom0to1(params_[idx]->getValue());
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && inHistory(id)) {
        recordUndo();
        gesturePushedHistory_ = true;
    }
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && inHistory(id)) {
        recordUndo(hba::studio::parameterTag(static_cast<int>(id)));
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
        p->setValueNotifyingHost(p->convertTo0to1(clampToRange(spec(id), real)));
    processor_.exporter.invalidate();
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
    if (gestureDepth_ > 0)
        --gestureDepth_;
    if (gestureDepth_ == 0 && gesturePushedHistory_) {
        gesturePushedHistory_ = false;
        processor_.history.dropIfUnchanged(captureSnapshot());
    }
}

ModRoute PluginModel::modRoute(int slot) const {
    return (slot >= 0 && slot < kModSlotCount) ? routes_[static_cast<std::size_t>(slot)] : ModRoute{};
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    routes_ = processor_.matrix.routes();
    if (routes_[static_cast<std::size_t>(slot)] == route)
        return;
    routes_[static_cast<std::size_t>(slot)] = route;
    processor_.matrix.setRoutes(routes_);
    routesRevision_ = processor_.matrix.revision();
    processor_.exporter.invalidate();
}

void PluginModel::beginMatrixEdit() { recordUndo(); }

Curve PluginModel::modCurve(int mod) const { return processor_.curves.get(std::clamp(mod, 0, kModCount - 1)); }

void PluginModel::setModCurve(int mod, const Curve& curve) {
    processor_.curves.set(std::clamp(mod, 0, kModCount - 1), curve);
    processor_.exporter.invalidate();
}

void PluginModel::refreshVisuals() {
    if (processor_.matrix.revision() != routesRevision_)
        readMatrix();
    if (processor_.hasLiveTelemetry()) {
        lastTel_ = processor_.readTelemetry();
        float pL = lastTel_.outPeakL;
        float pR = lastTel_.outPeakR;
        float grDb = lastTel_.gainReductionDb;
        processor_.consumeMeterPeaks(pL, pR, grDb);
        visuals_.peakDbLeft = hba::ui::linearToDb(pL);
        visuals_.peakDbRight = hba::ui::linearToDb(pR);
        visuals_.gainReductionDb = grDb;
        visuals_.sounding = lastTel_.sounding;
        visuals_.keyActive = lastTel_.keyActive;
        visuals_.sampleRate = lastTel_.sampleRate;
        visuals_.osFactor = lastTel_.osFactor;
        visuals_.latencySamples = lastTel_.latencySamples;

        visuals_.barkMain = lastTel_.barkMain;
        visuals_.barkKey = lastTel_.barkKey;
        visuals_.barkGainDb = lastTel_.barkGainDb;
        visuals_.barkPart = lastTel_.barkPart;
        visuals_.barkCollision = lastTel_.barkCollision;

        visuals_.rawPhaseErrDeg = lastTel_.rawPhaseErrDeg;
        visuals_.lockedPhaseErrDeg = lastTel_.lockedPhaseErrDeg;
        visuals_.subCoherence = lastTel_.subCoherence;
        visuals_.collisionPeak = lastTel_.collisionPeak;

        visuals_.peerActive = lastTel_.peerActive;
        visuals_.peerRole = lastTel_.peerRole;
        visuals_.peerRms = lastTel_.peerRms;

        visuals_.modPhases = lastTel_.modPhases;
        visuals_.modTimes = lastTel_.modTimes;
        visuals_.modClocks = lastTel_.modClocks;
        visuals_.sourceValues = lastTel_.sourceValues;
        visuals_.playedDests = lastTel_.playedDests;

        for (int s = 0; s < kModSlotCount; ++s) {
            const auto& r = routes_[static_cast<std::size_t>(s)];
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
        visuals_.osFactor = oversampleFactorFor(processor_.currentParams());
        visuals_.latencySamples = processor_.getLatencySamples();
        visuals_.sounding = false;
        visuals_.keyActive = false;
        visuals_.peakDbLeft = -100.0f;
        visuals_.peakDbRight = -100.0f;
    }
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    auto opt = processor_.presets.at(index);
    if (!opt)
        return false;
    Preset copy = std::move(*opt);
    key = static_cast<std::uint64_t>(std::hash<std::string>{}(serialisePreset(copy)));
    job = [copy = std::move(copy)]() -> std::array<float, 24> {
        std::array<float, 24> print{};
        AuditionScene scene = AuditionScene::kickSub;
        if (copy.category == "Stereo Parting" || copy.category == "Vocal & Lead Pocket")
            scene = AuditionScene::vocalPad;
        else if (copy.category == "STN & Drum Glue")
            scene = AuditionScene::snareSynth;
        else if (copy.category == "Sympathetic Magnet" || copy.category == "Master Bus Field")
            scene = AuditionScene::breakReese;
        const auto rendered = renderAudition(copy.params, copy.routes, copy.curves, scene, 24000.0, 136.0, 1, 0, false);
        const int n = static_cast<int>(rendered.left.size());
        if (n < 24)
            return print;
        float maxV = 1.0e-5f;
        for (int b = 0; b < 24; ++b) {
            const int a0 = (b * n) / 24;
            const int a1 = std::max(a0 + 1, ((b + 1) * n) / 24);
            double acc = 0.0;
            for (int i = a0; i < a1; ++i)
                acc += static_cast<double>(rendered.left[static_cast<std::size_t>(i)]) *
                           rendered.left[static_cast<std::size_t>(i)] +
                       static_cast<double>(rendered.right[static_cast<std::size_t>(i)]) *
                           rendered.right[static_cast<std::size_t>(i)];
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
    return names_[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))];
}

void PluginModel::setMacroName(int k, const std::string& name) {
    const auto idx = static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1));
    auto names = processor_.matrix.macroNames();
    if (names[idx] == name)
        return;
    recordUndo();
    names[idx] = name;
    processor_.matrix.setMacroNames(names);
    names_ = std::move(names);
    routesRevision_ = processor_.matrix.revision();
}

void PluginModel::loadPreset(int index) {
    recordUndo();
    processor_.presets.load(index);
    readMatrix();
    processor_.history.dropIfUnchanged(captureSnapshot());
    processor_.exporter.invalidate();
}

void PluginModel::stepPreset(int delta) {
    recordUndo();
    processor_.presets.step(delta);
    readMatrix();
    processor_.history.dropIfUnchanged(captureSnapshot());
    processor_.exporter.invalidate();
}

void PluginModel::savePreset() {
    saveDialog_.open(
        processor_.presets.currentName(),
        [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); }, dragSource_);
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

void PluginModel::bounceExport() {
    ExportRequest req;
    req.params = processor_.currentParams();
    req.params[ParamId::quality] =
        static_cast<float>(processor_.renderQuality.played(req.params.choice(ParamId::quality), true));
    req.routes = processor_.matrix.routes();
    req.curves = processor_.curves.all();
    req.sampleRate = processor_.currentSampleRate();
    req.bpm = processor_.currentBpm();
    req.bars = 2;
    processor_.exporter.start(req, juce::String(processor_.presets.currentName()));
}

void PluginModel::dragExportedFile() {
    const auto file = processor_.exporter.readyFile();
    if (file.existsAsFile())
        hba::host::dragExternalFile(file, dragSource_);
    else
        bounceExport();
}

} // namespace cd
