// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/external_file_drag.h>
#include <hba/host/offline_export.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

namespace vr {

PluginModel::PluginModel(PluginProcessor& processor)
    : StudioPluginModel(processor, presetCarries),
      sequenceFiles_([this](const SequencePress& asked) -> std::shared_ptr<const SequenceFile> {
          auto bytes = sequenceMidi(asked.sound, [&] { return press_.load() != asked.press; });
          return bytes.empty() ? nullptr : std::make_shared<const SequenceFile>(std::move(bytes), asked.press);
      }) {}

PluginModel::~PluginModel() {
    ++press_;
    if (seqEditDepth_ > 0) {
        if (seqDirty_) {
            processor_.sequence.commit();
            processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
            seqDirty_ = false;
        }
        seqEditDepth_ = 0;
        dropIfUnchanged();
    }
    processor_.enqueueTouchPlay(false, 48, 0);
}

void PluginModel::set(ParamId id, float real) {
    StudioPluginModel::set(id, real);
    processor_.bouncer.invalidate();
    invalidateRest();
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    StudioPluginModel::setModRoute(slot, route);
    processor_.bouncer.invalidate();
    invalidateRest();
}

void PluginModel::setModCurve(int mod, const hba::dsp::Curve& curve) {
    StudioPluginModel::setModCurve(mod, curve);
    processor_.bouncer.invalidate();
}

void PluginModel::beginSeqEdit() {
    if (seqEditDepth_ == 0)
        recordUndoBoundary();
    ++seqEditDepth_;
}

void PluginModel::endSeqEdit() {
    if (seqEditDepth_ <= 0)
        return;
    --seqEditDepth_;
    if (seqEditDepth_ == 0) {
        if (seqDirty_) {
            processor_.sequence.commit();
            processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
            seqDirty_ = false;
        }
        dropIfUnchanged();
    }
}

void PluginModel::setSequence(const SeqPattern& seq) {
    if (seqEditDepth_ > 0) {
        processor_.sequence.setLive(seq);
        seqDirty_ = true;
    } else {
        recordUndoBoundary();
        processor_.sequence.set(seq);
        processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
        dropIfUnchanged();
    }
    processor_.bouncer.invalidate();
}

void PluginModel::refreshVisuals() {
    visuals_ = processor_.telemetry.read();
    invalidateRest();
}

void PluginModel::setTouchPlay(bool active, int midiNote, int chordMode) {
    processor_.enqueueTouchPlay(active, midiNote, chordMode);
}

BounceRequest PluginModel::bounceRequest() const {
    BounceRequest req;
    req.params = processor_.currentParams();
    req.wheel = processor_.midiLearn().exportWheel(req.params[ParamId::macro1]);
    req.routes = processor_.playedRoutes();
    req.curves = processor_.curves.all();
    req.sequence = processor_.sequence.get();
    req.sampleRate = processor_.sampleRate();
    req.bpm = processor_.lastBpm();
    const int qStep = processor_.renderQuality.played(req.params.choice(ParamId::quality), true);
    req.oversampling = kQualityFactors[static_cast<std::size_t>(qStep)];
    return req;
}

ui::BounceState PluginModel::bounceState() const {
    const auto state = processor_.bouncer.state();
    if (state != ui::BounceState::ready)
        return state;
    // The host can edit parameters and tempo without passing through the editor.
    return prepared_ && *prepared_ == bounceRequest() ? state : ui::BounceState::idle;
}

void PluginModel::prepareWavBounce(bool force) {
    const auto state = bounceState();
    if (state == ui::BounceState::rendering)
        return;
    if (!force && state == ui::BounceState::ready && processor_.bouncer.file().existsAsFile())
        return;
    const auto req = bounceRequest();
    if (processor_.bouncer.start(req, processor_.presets.currentName()))
        prepared_ = req;
}

void PluginModel::startWavDrag() {
    if (bounceState() == ui::BounceState::ready) {
        const auto wav = processor_.bouncer.file();
        if (wav.existsAsFile()) {
            hba::host::dragExternalFile(wav, dragSource_);
            return;
        }
    }
    prepareWavBounce(false);
}

void PluginModel::prepareMidi() {
    const auto sound = bounceRequest();
    if (pressed_ == sound)
        return;
    pressed_ = sound;
    sequenceFiles_.request({sound, ++press_});
}

std::shared_ptr<const PluginModel::SequenceFile> PluginModel::sequenceFile() const {
    auto written = sequenceFiles_.latest();
    return written && written->press == press_.load() ? written : nullptr;
}

void PluginModel::startMidiDrag() {
    const auto written = sequenceFile();
    if (!written)
        return;
    juce::String safeName(processor_.presets.currentName().empty() ? "Varactor" : processor_.presets.currentName());
    safeName = juce::File::createLegalFileName(safeName).trim();
    if (safeName.isEmpty())
        safeName = "Varactor";
    const auto midFile = hba::host::writeTempMidiFile("Varactor", safeName + ".mid", written->bytes);
    if (midFile.existsAsFile())
        hba::host::dragExternalFile(midFile, dragSource_);
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= std::ssize(all))
        return false;
    const Preset& preset = all[static_cast<std::size_t>(index)];
    hba::core::Fnv1a h;
    for (char ch : preset.name)
        h.add(static_cast<float>(static_cast<unsigned char>(ch)));
    for (float v : preset.params.values)
        h.add(v);
    for (const auto& c : preset.curves) {
        h.add(static_cast<float>(c.count));
        const int n = std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints);
        for (int i = 0; i < n; ++i) {
            const auto& pt = c.points[static_cast<std::size_t>(i)];
            h.add(pt.x);
            h.add(pt.y);
            h.add(pt.tension);
            h.add(static_cast<float>(pt.segment));
        }
    }
    for (const auto& r : preset.routes) {
        h.add(static_cast<float>(r.source));
        h.add(static_cast<float>(r.dest));
        h.add(r.amount);
        h.add(static_cast<float>(r.via));
        h.add(static_cast<float>(r.map.count));
        const int mn = std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints);
        for (int i = 0; i < mn; ++i) {
            const auto& pt = r.map.points[static_cast<std::size_t>(i)];
            h.add(pt.x);
            h.add(pt.y);
            h.add(pt.tension);
            h.add(static_cast<float>(pt.segment));
        }
    }
    for (const auto& st : preset.sequence.steps) {
        h.add(st.active ? 1.0f : 0.0f);
        h.add(static_cast<float>(st.semi));
        h.add(st.accent ? 1.0f : 0.0f);
        h.add(st.slide ? 1.0f : 0.0f);
        h.add(static_cast<float>(st.ratchet));
        h.add(static_cast<float>(st.prob));
        h.add(st.foldLock);
        h.add(st.cutoffLock);
        h.add(st.pingLock);
    }
    key = h.value();

    job = [preset]() -> std::array<float, 24> {
        constexpr double kSr = 24000.0;
        constexpr int kFrames = 14400;
        Engine eng;
        eng.prepare(kSr, 256);
        eng.setRoutes(preset.routes);
        eng.setModCurves(preset.curves);
        eng.setSequence(preset.sequence);
        eng.setOversamplingOverride(1);
        eng.syncParams(preset.params);
        eng.noteOn(48, 0.90f);
        if (static_cast<SeqMode>(preset.params.choice(ParamId::seqMode)) != SeqMode::seq) {
            eng.noteOn(55, 0.80f);
            eng.noteOn(58, 0.78f);
        }

        std::array<float, 24> bars{};
        std::array<float, 256> bL{}, bR{};
        const Expression expr{};
        int count = 0;
        for (int pos = 0; pos < kFrames; pos += 256) {
            const int n = std::min(256, kFrames - pos);
            eng.process(preset.params, {132.0, static_cast<double>(pos) / 10909.0, true}, expr, bL.data(), bR.data(),
                        n);
            if (pos >= 2560) {
                const auto& snap = eng.telemetry();
                for (int b = 0; b < 24; ++b) {
                    const int sIdx = (b * kTelemetrySpecBins) / 24;
                    bars[static_cast<std::size_t>(b)] += snap.spectrum[static_cast<std::size_t>(sIdx)];
                }
                ++count;
            }
        }
        float peak = 0.05f;
        for (float& v : bars) {
            v = (count > 0) ? (v / static_cast<float>(count)) : 0.0f;
            peak = std::max(peak, v);
        }
        for (float& v : bars)
            v = std::clamp(v / peak, 0.04f, 1.0f);
        return bars;
    };
    return true;
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.sequence = processor_.sequence.get();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    if (!(processor_.sequence.get() == snapshot.sequence)) {
        processor_.sequence.set(snapshot.sequence);
        processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
    }
}

void PluginModel::restored() {
    processor_.bouncer.invalidate();
    invalidateRest();
}

hba::core::Level PluginModel::noteLevel(const Params& params) const {
    constexpr int kNote = 48;
    constexpr double kSeconds = 0.60;
    constexpr int kBlock = 256;
    const double rate = processor_.sampleRate() > 8000.0 ? processor_.sampleRate() : 48000.0;
    Params eval = params;
    // Measure direct voice loudness regardless of step rests/probability on sequencer patches.
    eval[ParamId::seqMode] = 0.0f;
    auto engine = std::make_unique<Engine>();
    engine->prepare(rate, kBlock);
    engine->setRoutes(processor_.playedRoutes());
    engine->setModCurves(processor_.curves.all());
    engine->setSequence(processor_.sequence.get());
    engine->setOversamplingOverride(1);
    engine->syncParams(eval);
    engine->noteOn(kNote, 0.90f);
    const auto frames = static_cast<std::size_t>(std::lround(kSeconds * rate));
    std::vector<float> left(frames), right(frames);
    Transport tr{132.0, 0.0, true};
    const Expression expr{};
    for (std::size_t at = 0; at < frames; at += kBlock) {
        const int n = static_cast<int>(std::min<std::size_t>(kBlock, frames - at));
        engine->process(eval, tr, expr, left.data() + at, right.data() + at, n);
        tr.ppq += (tr.bpm / 60.0 / rate) * static_cast<double>(n);
    }
    return hba::core::measureLevel(left, right, rate);
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    if (values.size() != kParamCount)
        return std::nullopt;
    Params params;
    std::copy(values.begin(), values.end(), params.values.begin());
    return noteLevel(params);
}

} // namespace vr
