// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/audio_files.h>
#include <hba/host/external_file_drag.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ts {

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, presetCarries) {}

PluginModel::~PluginModel() { processor_.engine().setTouchPlayState(false, 0.5f, 0.5f, 60); }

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
    invalidateRest();
}

const Terrain& PluginModel::activeTerrain() const {
    const auto src = static_cast<SourceKind>(
        std::clamp<int>(static_cast<int>(std::lround(get(ParamId::source))), 0, kBuiltInSourceCount));
    if (src == SourceKind::userSample) {
        if (auto snap = processor_.samples.uiTerrainSnapshot(); snap && snap->valid() && snap->isUserSample) {
            cachedUserTerrain_ = std::move(snap);
            return *cachedUserTerrain_;
        }
    }
    const auto builtIn = (src == SourceKind::userSample) ? SourceKind::glassChoir : src;
    return processor_.engine().builtInTerrain(builtIn);
}

std::uint64_t PluginModel::terrainGeneration() const {
    const int src = std::clamp<int>(static_cast<int>(std::lround(get(ParamId::source))), 0, kBuiltInSourceCount);
    const int map = std::clamp<int>(static_cast<int>(std::lround(get(ParamId::mapMode))), 0, 2);
    return (processor_.samples.generation() << 8u) ^ static_cast<std::uint64_t>(src * 16 + map);
}

void PluginModel::setTouchPlay(bool active, float x, float y, int midiNote, int chordMode) {
    processor_.engine().setTouchPlayState(active, x, y, midiNote, chordMode);
}

bool PluginModel::importSampleFile(const juce::File& file) {
    const auto before = captureSnapshot();
    std::string error;
    if (!processor_.samples.importFile(file, &error)) {
        tell("Audio file not loaded", juce::String::fromUTF8(error.c_str()));
        return false;
    }
    processor_.bouncer.invalidate();
    if (!applyingSnapshot_ && !(captureSnapshot() == before))
        processor_.history.push(before);
    invalidateRest();
    return true;
}

void PluginModel::openSampleBrowser() {
    fileChooser_ = std::make_unique<juce::FileChooser>("Load Audio Sample into HBA-G96",
                                                       juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                       hba::host::audioFileWildcards());
    constexpr auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser_->launchAsync(flags, [this](const juce::FileChooser& chooser) {
        const auto file = chooser.getResult();
        if (file.existsAsFile())
            importSampleFile(file);
    });
}

void PluginModel::clearUserSample() {
    const auto before = captureSnapshot();
    processor_.samples.clear();
    if (static_cast<SourceKind>(std::lround(get(ParamId::source))) == SourceKind::userSample) {
        if (auto* p = params_[static_cast<std::size_t>(ParamId::source)]) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(SourceKind::glassChoir)));
            p->endChangeGesture();
        }
    }
    processor_.bouncer.invalidate();
    if (!applyingSnapshot_ && !(captureSnapshot() == before))
        processor_.history.push(before);
    invalidateRest();
}

BounceRequest PluginModel::bounceRequest() const {
    BounceRequest req;
    req.params = processor_.currentParams();
    req.wheel = processor_.midiLearn().exportWheel(req.params[ParamId::macro1]);
    req.routes = processor_.playedRoutes();
    req.curves = processor_.curves.all();
    req.tuning = processor_.tuning.currentTable(static_cast<double>(req.params[ParamId::refPitch]));
    if (auto snap = processor_.samples.uiTerrainSnapshot(); snap && snap->valid() && snap->isUserSample)
        req.userTerrain = std::move(snap);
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
            const auto& pt = r.map.points[static_cast<std::size_t>(i)];
            h.add(pt.x);
            h.add(pt.y);
            h.add(pt.tension);
            h.add(static_cast<float>(pt.segment));
        }
    }
    for (const auto& c : preset.curves) {
        h.add(static_cast<float>(c.count));
        for (int i = 0; i < c.count; ++i) {
            const auto& pt = c.points[static_cast<std::size_t>(i)];
            h.add(pt.x);
            h.add(pt.y);
            h.add(pt.tension);
            h.add(static_cast<float>(pt.segment));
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
        eng.noteOn(48, 0.85f);
        eng.noteOn(55, 0.78f);
        eng.noteOn(60, 0.76f);

        std::array<float, 24> bars{};
        std::array<float, 256> bL{}, bR{};
        const Expression expr{};
        TelemetrySnapshot snap{};
        int count = 0;
        for (int pos = 0; pos < kFrames; pos += 256) {
            const int n = std::min(256, kFrames - pos);
            eng.process(preset.params, {120.0, pos / 12000.0, true}, expr, bL.data(), bR.data(), n, &snap);
            if (pos >= 3200) {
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
    if (auto snap = processor_.samples.uiTerrainSnapshot(); snap && snap->valid() && snap->isUserSample) {
        engine->writableUserTerrain() = *snap;
        engine->publishUserTerrain();
    }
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

} // namespace ts
