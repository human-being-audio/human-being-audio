// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/external_file_drag.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace vn {

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, presetCarries) {
    sample_ = processor_.samples.current();
    seenLoads_ = processor_.samples.loads();
}

bool PluginModel::loadSampleFile(const std::string& path) {
    if (!juce::File::isAbsolutePath(path))
        return false;
    return processor_.samples.load(juce::File(path));
}

PluginModel::~PluginModel() { processor_.engine().setTouchPlayState(false, 60); }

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

void PluginModel::refreshVisuals() {
    processor_.tuning.pollExternalChange();
    visuals_ = processor_.telemetry.read();
    if (auto now = processor_.samples.current(); now != sample_) {
        sample_ = std::move(now);
        processor_.bouncer.invalidate();
    }
    // A file the player just loaded is what they want to hear: the source moves to it, as one undo step.
    if (const auto loads = processor_.samples.loads(); loads != seenLoads_) {
        seenLoads_ = loads;
        if (static_cast<int>(std::lround(get(ParamId::source))) != kUserSource) {
            begin(ParamId::source);
            set(ParamId::source, static_cast<float>(kUserSource));
            end(ParamId::source);
        }
    }
    invalidateRest();
}

void PluginModel::setTouchPlay(bool active, int midiNote, int chordMode) {
    processor_.engine().setTouchPlayState(active, midiNote, chordMode);
}

BounceRequest PluginModel::bounceRequest() const {
    BounceRequest req;
    req.params = processor_.currentParams();
    req.wheel = processor_.midiLearn().exportWheel(req.params[ParamId::macro1]);
    req.routes = processor_.playedRoutes();
    req.curves = processor_.curves.all();
    req.tuning = processor_.tuning.currentTable(static_cast<double>(req.params[ParamId::refPitch]));
    req.sampleRate = processor_.sampleRate();
    req.bpm = processor_.lastBpm();
    req.userSample = processor_.samples.current();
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
    processor_.tuning.pollExternalChange();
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
    processor_.tuning.pollExternalChange();
    if (bounceState() == ui::BounceState::ready) {
        const auto wav = processor_.bouncer.file();
        if (wav.existsAsFile()) {
            hba::host::dragExternalFile(wav, dragSource_);
            return;
        }
    }
    prepareWavBounce(false);
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= std::ssize(all))
        return false;
    const Preset preset = all[static_cast<std::size_t>(index)];
    hba::core::Fnv1a h;
    for (char ch : preset.name)
        h.add(static_cast<float>(static_cast<unsigned char>(ch)));
    for (float v : preset.params.values)
        h.add(v);
    for (const auto& r : preset.routes) {
        h.add(static_cast<float>(r.source));
        h.add(static_cast<float>(r.dest));
        h.add(r.amount);
        h.add(static_cast<float>(r.via));
        h.add(static_cast<float>(r.map.count));
        for (int i = 0; i < r.map.count; ++i) {
            h.add(r.map.points[static_cast<std::size_t>(i)].x);
            h.add(r.map.points[static_cast<std::size_t>(i)].y);
            h.add(r.map.points[static_cast<std::size_t>(i)].tension);
            h.add(static_cast<float>(r.map.points[static_cast<std::size_t>(i)].segment));
        }
    }
    for (const auto& c : preset.curves) {
        h.add(static_cast<float>(c.count));
        for (int i = 0; i < c.count; ++i) {
            h.add(c.points[static_cast<std::size_t>(i)].x);
            h.add(c.points[static_cast<std::size_t>(i)].y);
            h.add(c.points[static_cast<std::size_t>(i)].tension);
            h.add(static_cast<float>(c.points[static_cast<std::size_t>(i)].segment));
        }
    }
    key = h.value();

    job = [preset]() -> std::array<float, 24> {
        constexpr double kSr = 24000.0;
        constexpr int kFrames = 14400; // 0.6 s fast acoustic fingerprint
        Engine eng;
        eng.prepare(kSr, 256);
        eng.setRoutes(preset.routes);
        eng.setModCurves(preset.curves);
        eng.setOversamplingOverride(1);
        eng.setNonRealtime(true);
        eng.setNoteParams(preset.params);
        eng.noteOn(48, 0.85f);
        eng.noteOn(55, 0.78f);
        eng.noteOn(60, 0.76f);

        std::array<float, 24> bars{};
        std::array<float, 256> bL{}, bR{};
        const Expression expr{};
        int count = 0;
        for (int pos = 0; pos < kFrames; pos += 256) {
            const int n = std::min(256, kFrames - pos);
            eng.process(preset.params, {120.0, pos / 12000.0, true}, expr, bL.data(), bR.data(), n);
            if (pos >= 3200) {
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

hba::core::Level PluginModel::noteLevel(const Params& params) const {
    constexpr int kNote = 48;
    constexpr double kSeconds = 0.60;
    constexpr int kBlock = 256;
    const double rate = processor_.sampleRate() > 8000.0 ? processor_.sampleRate() : 48000.0;
    auto engine = std::make_unique<Engine>();
    engine->prepare(rate, kBlock);
    engine->setRoutes(processor_.playedRoutes());
    engine->setModCurves(processor_.curves.all());
    engine->setTuning(processor_.tuning.currentTable(static_cast<double>(params[ParamId::refPitch])));
    engine->setOversamplingOverride(1);
    engine->setNonRealtime(true);
    engine->setNoteParams(params);
    // The player's own sample, held for the whole measurement; Slice mode's keys start at the first slice.
    const auto user = processor_.samples.current();
    engine->setUserSample(user, 1);
    const bool slicing = static_cast<PlayMode>(params.choice(ParamId::playMode)) == PlayMode::slice;
    engine->noteOn(slicing ? kSliceBaseNote : kNote, 0.88f);
    const auto frames = static_cast<std::size_t>(std::lround(kSeconds * rate));
    std::vector<float> left(frames), right(frames);
    Transport tr{120.0, 0.0, true};
    const Expression expr{};
    for (std::size_t at = 0; at < frames; at += kBlock) {
        const int n = static_cast<int>(std::min<std::size_t>(kBlock, frames - at));
        engine->process(params, tr, expr, left.data() + at, right.data() + at, n);
        tr.ppq += (tr.bpm / 60.0 / rate) * static_cast<double>(n);
    }
    return hba::core::measureLevel(left, right, rate);
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params p = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        p[static_cast<ParamId>(i)] = clampValue(kParams[i], values[i]);
    return noteLevel(p);
}

} // namespace vn
