// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/dsp/log_spectrum.h>
#include <hba/host/audio_files.h>
#include <hba/host/external_file_drag.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>
#include <vector>

namespace so {

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, presetCarries) {}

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

PluginProcessor::HistorySnapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.image = image();
    return s;
}

void PluginModel::applySnapshot(const PluginProcessor::HistorySnapshot& s) {
    // Setting an image, the same one too, cancels the import under way (refreshVisuals).
    if (processor_.images.get() != s.image)
        processor_.images.set(s.image);
    StudioPluginModel::applySnapshot(s);
}

void PluginModel::chooseImage() {
    chooser_ = std::make_unique<juce::FileChooser>("Import a sound or picture", juce::File{},
                                                   hba::host::audioFileWildcards() + ";*.png");
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this](const juce::FileChooser& dialog) {
                              if (auto file = dialog.getResult(); file != juce::File{})
                                  importFile(file);
                          });
}

void PluginModel::importFile(juce::File file) {
    auto& job = processor_.imageImport;
    job.revision = processor_.images.revision();
    if (!job.analysis) {
        using Import = PluginProcessor::ImageImport;
        try {
            job.analysis.emplace([](const Import::Request& req) {
                return std::make_shared<Import::Result>(Import::Result{loadImage(req.file), req.id});
            });
        } catch (const std::exception&) {
            job.status = "Could not start analysis. Try again.";
            return;
        }
    }
    job.pending = ++job.next;
    job.status = "Analysing…";
    job.analysis->request({std::move(file), job.pending});
}

void PluginModel::setImage(ImagePtr next) {
    auto& job = processor_.imageImport;
    job.pending = 0;
    job.status.clear();
    if (next == image())
        return;
    beginEdit();
    processor_.images.set(next);
    begin(ParamId::importMix);
    set(ParamId::importMix, next ? 1.f : 0.f);
    end(ParamId::importMix);
    endEdit();
}

void PluginModel::refreshVisuals() {
    auto& job = processor_.imageImport;
    if (!job.status.empty() && job.revision != processor_.images.revision()) {
        job.status.clear();
        job.pending = 0;
    }
    if (job.analysis && !editing()) {
        if (job.analysis->failed()) {
            job.analysis.reset();
            if (std::exchange(job.pending, 0))
                job.status = "Could not analyse this file. Try again.";
        } else if (const auto ready = job.analysis->latest(); ready && ready->id == job.next) {
            job.analysis.reset();
            if (std::exchange(job.pending, 0)) {
                if (ready->data.image)
                    setImage(ready->data.image);
                else
                    job.status = ready->data.error;
            }
        }
    }
    visuals_ = processor_.telemetry.read();
    invalidateRest();
}

void PluginModel::setTouchPlay(bool active, int midiNote, int chordMode) {
    processor_.engine().setTouchPlayState(active, midiNote, chordMode);
}

void PluginModel::selectAudition(ui::Audition next) {
    if (next == audition_)
        return;
    audition_ = next;
    processor_.bouncer.invalidate();
}

BounceRequest PluginModel::bounceRequest() const {
    BounceRequest req;
    req.image = image();
    req.params = processor_.currentParams();
    req.wheel = processor_.midiLearn().exportWheel(req.params[ParamId::macro1]);
    req.routes = processor_.playedRoutes();
    req.curves = processor_.curves.all();
    req.sampleRate = processor_.sampleRate();
    req.bpm = processor_.lastBpm();
    req.barQuarters = processor_.lastBar();
    const int qStep = processor_.renderQuality.played(req.params.choice(ParamId::quality), true);
    req.oversampling = kQualityFactors[static_cast<std::size_t>(qStep)];
    req.audition = audition_;
    return req;
}

ui::BounceState PluginModel::bounceState() const {
    const auto state = processor_.bouncer.state();
    if (state != ui::BounceState::ready)
        return state;
    // The host can edit parameters and tempo without passing through the editor.
    if (!prepared_ || *prepared_ != bounceRequest())
        return ui::BounceState::idle;
    return missingFile_ ? ui::BounceState::failed : state;
}

void PluginModel::prepareWavBounce(bool force) {
    const auto state = bounceState();
    if (state == ui::BounceState::rendering)
        return;
    if (!force && state == ui::BounceState::ready && processor_.bouncer.file().existsAsFile())
        return;
    const auto req = bounceRequest();
    if (processor_.bouncer.start(req, processor_.presets.currentName())) {
        prepared_ = req;
        missingFile_ = false;
    }
}

void PluginModel::startWavDrag() {
    if (bounceState() != ui::BounceState::ready)
        return;
    const auto wav = processor_.bouncer.file();
    missingFile_ = !wav.existsAsFile();
    if (!missingFile_)
        hba::host::dragExternalFile(wav, dragSource_);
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
    if (preset.image)
        for (const auto& frame : preset.image->amplitudes)
            for (float v : frame)
                h.add(v);
    key = h.value();

    job = [preset]() -> std::array<float, 24> {
        constexpr double kSr = 24000.0;
        constexpr int kFrames = 14400; // 0.6 s fast acoustic fingerprint
        Engine eng;
        eng.prepare(kSr, 256);
        eng.setImage(preset.image.get());
        eng.setRoutes(preset.routes);
        eng.setModCurves(preset.curves);
        eng.setOversamplingOverride(1);
        eng.setVoicing(static_cast<VoiceMode>(preset.params.choice(ParamId::voiceMode)),
                       static_cast<GlideMode>(preset.params.choice(ParamId::glideMode)));
        eng.prepareInput(preset.params, {120., 0., true});
        eng.noteOn(48, 0.85f);
        eng.noteOn(55, 0.78f);
        eng.noteOn(60, 0.76f);

        // Only the library needs this analysis. Live views use the partials themselves.
        hba::dsp::LogSpectrum<48> spectrum;
        spectrum.prepare(kSr);
        std::array<float, 24> bars{};
        std::array<float, 256> bL{}, bR{};
        const Expression expr{};
        int count = 0;
        for (int pos = 0; pos < kFrames; pos += 256) {
            const int n = std::min(256, kFrames - pos);
            eng.process(preset.params, {120.0, pos / 12000.0, true}, expr, bL.data(), bR.data(), n);
            for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i)
                spectrum.push(.5f * (bL[i] + bR[i]));
            if (pos >= 3200) {
                for (std::size_t b = 0; b < bars.size(); ++b)
                    bars[b] += spectrum.smoothed[b * 2];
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
    const double rate = processor_.sampleRate();
    auto engine = std::make_unique<Engine>();
    engine->prepare(rate, kBlock);
    const auto map = image();
    engine->setImage(map.get());
    engine->setRoutes(processor_.playedRoutes());
    engine->setModCurves(processor_.curves.all());
    engine->setOversamplingOverride(1);
    engine->setVoicing(static_cast<VoiceMode>(params.choice(ParamId::voiceMode)),
                       static_cast<GlideMode>(params.choice(ParamId::glideMode)));
    engine->prepareInput(params, {120., 0., true});
    engine->noteOn(kNote, 0.88f);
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

} // namespace so
