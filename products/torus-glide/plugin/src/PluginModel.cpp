// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/external_file_drag.h>
#include <hba/kit/library.h>

#include "MidiExporter.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace tg {

namespace {
// Undo and A/B hold the sound, not the performance: the pad's position, touch and drone latch, Touch Play, the CPU
// Quality setting and Bypass (the host's own bypass) are never recorded, restored or compared.
bool inHistory(ParamId id) {
    switch (id) {
    case ParamId::quality:
    case ParamId::bypass:
    case ParamId::padX:
    case ParamId::padY:
    case ParamId::padTouch:
    case ParamId::padHold:
    case ParamId::touchPlay:
        return false;
    default:
        return true;
    }
}

// What a sound is made of: the parameters, the routes with their maps, the modulators' curves and the chord scenes.
// A preset's print is keyed by it.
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
        const auto src = static_cast<int>(r.source), dest = static_cast<int>(r.dest), via = static_cast<int>(r.via);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&via, sizeof via);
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

// The sound, tempo and sample rate a loop is made at. Not its note: a playing track changes notes faster than a loop
// renders, and the WAV corner names the note the file holds.
std::uint64_t resampleKey(const RenderRequest& r) {
    hba::core::Fnv1a key;
    return key(soundKey(r.params, r.routes, r.curves, r.matrix))(r.bpm)(r.sampleRate).value();
}
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory) {
    visuals_ = processor_.telemetry.read();
}

void PluginModel::set(ParamId id, float real) {
    // The morph moved by hand takes over from a key switch's chord.
    if (id == ParamId::morph)
        processor_.clearKeySwitch();
    StudioPluginModel::set(id, real);
}

void PluginModel::setModCurve(int mod, const hba::dsp::Curve& curve) {
    StudioPluginModel::setModCurve(mod, curve);
    processor_.resampler.invalidate();
}

void PluginModel::loadPreset(int index) {
    processor_.clearKeySwitch();
    StudioPluginModel::loadPreset(index);
}

void PluginModel::stepPreset(int delta) {
    processor_.clearKeySwitch();
    StudioPluginModel::stepPreset(delta);
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.matrix = processor_.matrix.get();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    if (!(processor_.matrix.get() == snapshot.matrix))
        processor_.matrix.set(snapshot.matrix);
}

void PluginModel::setInGesture(ParamId id, float real) {
    beginJoined(id);
    set(id, real);
    end(id);
}

void PluginModel::refreshVisuals() {
    visuals_ = processor_.telemetry.read();
    invalidateRest();
    keepResampleCurrent();
}

void PluginModel::keepResampleCurrent() {
    auto& resampler = processor_.resampler;
    const auto state = resampler.state();
    if (state != ui::ResampleState::ready && state != ui::ResampleState::rendering)
        return;
    const std::uint64_t now = resampleKey(resampleRequest());
    const double ms = juce::Time::getMillisecondCounterHiRes();
    if (now != resampleSeenKey_) {
        resampleSeenKey_ = now;
        resampleSeenAt_ = ms;
    }
    if (now != resampler.key() && ms - resampleSeenAt_ >= kExportSettleMs)
        resampler.invalidate();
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

RenderRequest PluginModel::resampleRequest() const {
    const auto perf = processor_.lastPerformance();
    RenderRequest req;
    req.params = processor_.currentParams();
    req.routes = processor_.playedRoutes();
    req.curves = processor_.curves.all();
    req.matrix = processor_.matrix.get();
    req.note = perf.note;
    req.bpm = perf.bpm;
    req.sampleRate = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    return req;
}

void PluginModel::startResample() {
    const auto req = resampleRequest();
    const std::uint64_t key = resampleKey(req);
    if (processor_.resampler.start(req, juce::String(processor_.presets.currentName()), key))
        resampleSeenKey_ = key;
}

void PluginModel::dragResampledWav() {
    if (resampleState() != ui::ResampleState::ready)
        return;
    const auto file = processor_.resampler.file();
    if (!file.existsAsFile())
        startResample();
    else if (dragSource_ != nullptr)
        hba::host::dragExternalFile(file, dragSource_);
}

void PluginModel::dragExportedMidi() {
    if (dragSource_ == nullptr)
        return;
    const auto perf = processor_.lastPerformance();
    const double sr = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    const auto file = MidiExporter::writeTempFile(processor_.currentParams(), processor_.playedRoutes(),
                                                  processor_.curves.all(), processor_.matrix.get(), perf.note, perf.bpm,
                                                  sr, juce::String(processor_.presets.currentName()));
    if (!file.existsAsFile()) {
        tell("MIDI export failed",
             "Could not write the MIDI file. Check that the temporary folder is writable, then try the export again.");
        return;
    }
    hba::host::dragExternalFile(file, dragSource_);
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
    engine->setRoutes(processor_.playedRoutes());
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
