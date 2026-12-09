// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/editor_scale.h>
#include <hba/host/mutate_amount.h>
#include <hba/host/external_file_drag.h>
#include <hba/kit/library.h>

#include "MidiExporter.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace tg {

namespace {
// Undo and A/B hold the sound, not the performance: the pad's position, touch and drone latch, the CPU Quality
// setting and Bypass (the host's own bypass) are never recorded, restored or compared.
bool inHistory(ParamId id) {
    switch (id) {
    case ParamId::quality:
    case ParamId::bypass:
    case ParamId::padX:
    case ParamId::padY:
    case ParamId::padTouch:
    case ParamId::padHold:
        return false;
    default:
        return true;
    }
}

std::int64_t nowMs() { return static_cast<std::int64_t>(juce::Time::currentTimeMillis()); }

// What a sound is made of: the parameters, the routes with their maps, the modulators' curves and the chord scenes.
// A preset's print and the resample are keyed by it.
std::uint64_t soundKey(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                       const SceneMatrix& matrix) {
    hba::core::Fnv1a h;
    const auto mix = [&h](const void* data, std::size_t size) { h.bytes(data, size); };
    mix(params.values.data(), sizeof(float) * params.values.size());
    const auto mixPoint = [&mix](const auto& pt) {
        const auto segment = static_cast<int>(pt.segment);
        mix(&pt.x, sizeof pt.x);
        mix(&pt.y, sizeof pt.y);
        mix(&pt.tension, sizeof pt.tension);
        mix(&segment, sizeof segment);
    };
    for (const auto& r : routes) {
        const auto src = static_cast<int>(r.source), dest = static_cast<int>(r.dest);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&r.amount, sizeof r.amount);
        mix(&r.map.count, sizeof r.map.count);
        for (int i = 0; i < std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints); ++i)
            mixPoint(r.map.points[static_cast<std::size_t>(i)]);
    }
    for (const auto& c : curves) {
        mix(&c.count, sizeof c.count);
        for (int i = 0; i < std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints); ++i)
            mixPoint(c.points[static_cast<std::size_t>(i)]);
    }
    for (const auto& scene : matrix.offsets)
        mix(scene.data(), sizeof(float) * scene.size());
    return h.value();
}
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i) {
        params_[i] = processor_.state.getParameter(std::string(kParamSpecs[i].key));
        jassert(params_[i] != nullptr);
    }
    readMatrix();
    visuals_ = processor_.telemetry.read();
}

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
    // The morph moved by hand takes over from a key switch's chord.
    if (id == ParamId::morph)
        processor_.clearKeySwitch();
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

void PluginModel::setInGesture(ParamId id, float real) {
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
    visuals_ = processor_.telemetry.read();
    invalidateRest();
    keepResampleCurrent();
}

void PluginModel::keepResampleCurrent() {
    auto& resampler = processor_.resampler;
    const auto state = resampler.state();
    if (state != ui::ResampleState::ready && state != ui::ResampleState::rendering)
        return;
    const std::uint64_t now =
        soundKey(processor_.currentParams(), processor_.routes(), processor_.curves.all(), processor_.matrix.get());
    const double ms = juce::Time::getMillisecondCounterHiRes();
    if (now != resampleSeenKey_) {
        resampleSeenKey_ = now;
        resampleSeenAt_ = ms;
    }
    if (now != resampler.key() && ms - resampleSeenAt_ >= kExportSettleMs)
        resampler.invalidate();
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
    processor_.resampler.invalidate();
}

void PluginModel::setSceneMatrix(const SceneMatrix& next) {
    if (processor_.matrix.get() == next)
        return;
    processor_.matrix.set(next);
    processor_.resampler.invalidate();
}

void PluginModel::optimizeVoiceLeading() {
    SceneMatrix m = processor_.matrix.get();
    tg::optimizeVoiceLeading(m, get(ParamId::anchorSub) >= 0.5f);
    m.isCustom = true;
    if (m == processor_.matrix.get())
        return;
    recordUndoBoundary();
    processor_.matrix.set(m);
    processor_.resampler.invalidate();
}

void PluginModel::resetSceneMatrix() {
    const int pack = std::clamp(static_cast<int>(std::lround(get(ParamId::voicingPack))), 0, kVoicingPackCount - 1);
    if (processor_.matrix.get() == matrixForPack(pack))
        return;
    recordUndoBoundary();
    processor_.matrix.loadPack(pack);
    processor_.resampler.invalidate();
}

bool PluginModel::captureHeldChord(int sceneIndex) {
    const auto snap = processor_.telemetry.read();
    if (snap.heldNoteCount <= 0)
        return false;
    const int rootPc = std::clamp(static_cast<int>(std::lround(get(ParamId::rootKey))), 0, 11);
    // The captured offsets are relative to the key in the octave of the lowest note held, so the chord transposes.
    const int lowestOct = std::max(1, (snap.heldNotes[0] / 12) - 1);
    const int refRootMidi = (lowestOct + 1) * 12 + rootPc;
    SceneMatrix m = processor_.matrix.get();
    if (!captureChordIntoScene(m, sceneIndex, snap.heldNotes.data(), snap.heldNoteCount, refRootMidi, true,
                               get(ParamId::anchorSub) >= 0.5f))
        return false;
    if (m == processor_.matrix.get())
        return true; // the same chord again: nothing to undo
    recordUndoBoundary();
    processor_.matrix.set(m);
    processor_.resampler.invalidate();
    return true;
}

void PluginModel::jumpToScene(int sceneIndex) {
    // The Morph that starts the next note on the chord, through the routes (the nearest it can reach).
    const float target = sceneMorph(sceneIndex);
    recordUndoBoundary(); // the whole jump is one undo step
    processor_.clearKeySwitch();
    if (get(ParamId::morphAuto) >= 0.5f)
        setInGesture(ParamId::morphAuto, 0.0f);
    setInGesture(ParamId::morph, target);
    dropIfUnchanged();
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const PresetData preset = all[static_cast<std::size_t>(index)];
    key = soundKey(preset.params, preset.routes, preset.curves, preset.matrix);
    // Half a second of F2 held, at 172 BPM from the loop's start; the print reads its settled end.
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 94;
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock, 2);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        engine->setSceneMatrix(preset.matrix);
        engine->noteOn(41, 0.95f);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(preset.params, Transport{172.0, ppq, true}, left.data() + at, right.data() + at, kBlock,
                            nullptr);
            ppq += 172.0 / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.clearKeySwitch();
    processor_.presets.load(index);
    processor_.resampler.invalidate();
    readMatrix();
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.clearKeySwitch();
    processor_.presets.step(delta);
    processor_.resampler.invalidate();
    readMatrix();
}

void PluginModel::startResample() {
    const auto perf = processor_.lastPerformance();
    RenderRequest req;
    req.params = processor_.currentParams();
    req.routes = processor_.routes();
    req.curves = processor_.curves.all();
    req.matrix = processor_.matrix.get();
    req.note = perf.note;
    req.bpm = perf.bpm;
    req.sampleRate = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    const std::uint64_t key = soundKey(req.params, req.routes, req.curves, req.matrix);
    if (processor_.resampler.start(req, juce::String(processor_.presets.currentName()), key))
        resampleSeenKey_ = key;
}

void PluginModel::dragResampledWav() {
    const auto file = processor_.resampler.file();
    if (dragSource_ == nullptr || !file.existsAsFile())
        return;
    hba::host::dragExternalFile(file, dragSource_);
}

void PluginModel::dragExportedMidi() {
    if (dragSource_ == nullptr)
        return;
    const auto perf = processor_.lastPerformance();
    const double sr = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    const auto file = MidiExporter::writeTempFile(processor_.currentParams(), processor_.routes(),
                                                  processor_.curves.all(), processor_.matrix.get(), perf.note, perf.bpm,
                                                  sr, juce::String(processor_.presets.currentName()));
    if (!file.existsAsFile()) {
        juce::AlertWindow::showMessageBoxAsync(
            juce::MessageBoxIconType::WarningIcon, "MIDI export failed",
            "Could not write the MIDI file. Check that the temporary folder is writable, then try the export again.");
        return;
    }
    hba::host::dragExternalFile(file, dragSource_);
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (!inHistory(static_cast<ParamId>(i)))
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParamSpecs[i].def;
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.routes();
    s.macroNames = processor_.macroNames();
    s.matrix = processor_.matrix.get();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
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
    if (!(processor_.matrix.get() == snapshot.matrix))
        processor_.matrix.set(snapshot.matrix);
    if (processor_.presets.currentName() != snapshot.presetName)
        processor_.presets.setCurrentName(snapshot.presetName);
    processor_.resampler.invalidate();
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

float PluginModel::mutateAmount() const { return hba::host::sessionMutateAmount(hba::host::sessionTree(processor_)); }

void PluginModel::setMutateAmount(float amount) {
    hba::host::setSessionMutateAmount(hba::host::sessionTree(processor_), amount);
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params p = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        p[static_cast<ParamId>(i)] = values[i];
    return noteLevel(p);
}

hba::core::Level PluginModel::noteLevel(const Params& params) const {
    constexpr int kBlock = 256;
    constexpr double kBpm = 172.0;
    constexpr double kBeats = 8.0;
    const double rate = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    auto engine = std::make_unique<Engine>();
    engine->prepare(rate, kBlock, 2);
    engine->setModCurves(processor_.curves.all());
    engine->setRoutes(processor_.routes());
    engine->setSceneMatrix(processor_.matrix.get());
    engine->noteOn(41, kShownVelocity);
    const auto frames = static_cast<std::size_t>(std::llround(kBeats * 60.0 / kBpm * rate));
    std::vector<float> left(frames), right(frames);
    for (std::size_t at = 0; at < frames; at += kBlock) {
        const int n = static_cast<int>(std::min<std::size_t>(kBlock, frames - at));
        const Transport transport{kBpm, static_cast<double>(at) / rate * kBpm / 60.0, true};
        engine->process(params, transport, left.data() + at, right.data() + at, n, nullptr);
    }
    return hba::core::measureLevel(left, right, rate);
}

} // namespace tg
