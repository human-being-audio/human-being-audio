// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/editor_scale.h>
#include <hba/host/external_file_drag.h>
#include <hba/host/mutate_amount.h>
#include <hba/host/user_library.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ts {

namespace {
const hba::host::UserLibrary& library() {
    static const hba::host::UserLibrary lib("Tessera");
    return lib;
}
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i)
        params_[i] = processor_.state.getParameter(std::string(kParams[i].key));
}

PluginModel::~PluginModel() { processor_.engine().setTouchPlayState(false, 0.5f, 0.5f, 60); }

float PluginModel::get(ParamId id) const {
    const auto idx = static_cast<std::size_t>(id);
    if (params_[idx] == nullptr)
        return kParams[idx].def;
    return params_[idx]->convertFrom0to1(params_[idx]->getValue());
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && gestureDepth_ == 0 && presetCarries(id))
        recordUndoBoundary();
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && gestureDepth_ == 0 && presetCarries(id)) {
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id),
                                         static_cast<std::int64_t>(juce::Time::currentTimeMillis()));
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

void PluginModel::beginPair(ParamId a, ParamId b) {
    if (!applyingSnapshot_ && gestureDepth_ == 0)
        recordUndoBoundary();
    gestureDepth_ += 2;
    if (auto* pa = params_[static_cast<std::size_t>(a)])
        pa->beginChangeGesture();
    if (auto* pb = params_[static_cast<std::size_t>(b)])
        pb->beginChangeGesture();
}

void PluginModel::set(ParamId id, float real) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->setValueNotifyingHost(p->convertTo0to1(clampValue(specOf(id), real)));
    processor_.bouncer.invalidate();
    invalidateRest();
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
    if (gestureDepth_ > 0 && --gestureDepth_ == 0 && !applyingSnapshot_)
        processor_.history.dropIfUnchanged(captureSnapshot());
}

void PluginModel::endPair(ParamId a, ParamId b) {
    end(a);
    end(b);
}

ModRoute PluginModel::modRoute(int slot) const {
    if (slot < 0 || slot >= kModSlotCount)
        return {};
    return processor_.modulation.routes()[static_cast<std::size_t>(slot)];
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    auto all = processor_.modulation.routes();
    all[static_cast<std::size_t>(slot)] = route;
    processor_.modulation.setRoutes(all);
    processor_.bouncer.invalidate();
    invalidateRest();
}

void PluginModel::setModCurve(int mod, const hba::dsp::Curve& curve) {
    processor_.curves.set(mod, curve);
    processor_.bouncer.invalidate();
}

std::string PluginModel::macroName(int k) const {
    if (k < 0 || k >= kMacroCount)
        return {};
    return processor_.modulation.macroNames()[static_cast<std::size_t>(k)];
}

void PluginModel::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= kMacroCount)
        return;
    auto names = processor_.modulation.macroNames();
    if (names[static_cast<std::size_t>(k)] == name)
        return;
    recordUndoBoundary();
    names[static_cast<std::size_t>(k)] = name;
    processor_.modulation.setMacroNames(names);
}

std::vector<std::string> PluginModel::favourites() const { return library().favourites({}, presets()); }
bool PluginModel::setFavourites(const std::vector<std::string>& names) { return library().setFavourites(names); }
std::vector<hba::kit::Shape> PluginModel::userShapes() const { return library().shapes(); }
bool PluginModel::setUserShapes(const std::vector<hba::kit::Shape>& shapes) { return library().setShapes(shapes); }
hba::kit::ShapeLibrary PluginModel::shapeLibrary() const { return library().shapeLibrary(); }
bool PluginModel::setShapeLibrary(const hba::kit::ShapeLibrary& lib) { return library().setShapeLibrary(lib); }

void PluginModel::refreshVisuals() {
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
    if (!processor_.samples.importFile(file))
        return false;
    processor_.bouncer.invalidate();
    if (!applyingSnapshot_ && !(captureSnapshot() == before))
        processor_.history.push(before);
    invalidateRest();
    return true;
}

void PluginModel::openSampleBrowser() {
    fileChooser_ = std::make_unique<juce::FileChooser>("Load Audio Sample into Tessera",
                                                       juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                       "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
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

void PluginModel::prepareWavBounce(bool force) {
    const auto st = processor_.bouncer.state();
    if (!force && (st == ui::BounceState::ready || st == ui::BounceState::rendering))
        return;
    BounceRequest req;
    req.params = processor_.currentParams();
    req.routes = processor_.modulation.routes();
    req.curves = processor_.curves.all();
    if (auto snap = processor_.samples.uiTerrainSnapshot(); snap && snap->valid() && snap->isUserSample) {
        req.hasUserTerrain = true;
        req.userTerrain = *snap;
    }
    req.sampleRate = processor_.sampleRate();
    req.bpm = processor_.lastBpm();
    const int qStep = processor_.renderQuality.played(req.params.choice(ParamId::quality), true);
    req.oversampling = kQualityFactors[static_cast<std::size_t>(qStep)];
    processor_.bouncer.start(req, processor_.presets.currentName());
}

void PluginModel::startWavDrag() {
    if (processor_.bouncer.state() == ui::BounceState::ready) {
        const auto wav = processor_.bouncer.file();
        if (wav.existsAsFile()) {
            hba::host::dragExternalFile(wav, dragSource_);
            return;
        }
    }
    prepareWavBounce(false);
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    Preset preset;
    if (!processor_.presets.presetAt(index, preset))
        return false;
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

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.presets.load(index);
    processor_.bouncer.invalidate();
    invalidateRest();
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
    processor_.bouncer.invalidate();
    invalidateRest();
}

void PluginModel::savePreset() {
    const auto current = processor_.presets.currentName();
    saveDialog_.open(current.empty() ? std::string("Custom Tessera") : current,
                     [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); });
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (!presetCarries(id))
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParams[i].def;
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.modulation.routes();
    s.macroNames = processor_.modulation.macroNames();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (!presetCarries(id) || params_[i] == nullptr)
            continue;
        params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(snapshot.params[i]));
    }
    processor_.curves.setAll(snapshot.curves);
    processor_.modulation.setRoutes(snapshot.routes);
    processor_.modulation.setMacroNames(snapshot.macroNames);
    if (!snapshot.presetName.empty())
        processor_.presets.setCurrentName(snapshot.presetName);
    processor_.bouncer.invalidate();
    applyingSnapshot_ = false;
    invalidateRest();
}

void PluginModel::recordUndoBoundary() {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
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

hba::core::Level PluginModel::noteLevel(const Params& params) const {
    constexpr int kNote = 48;
    constexpr double kSeconds = 0.60;
    constexpr int kBlock = 256;
    const double rate = processor_.sampleRate() > 8000.0 ? processor_.sampleRate() : 48000.0;
    auto engine = std::make_unique<Engine>();
    engine->prepare(rate, kBlock);
    engine->setRoutes(processor_.modulation.routes());
    engine->setModCurves(processor_.curves.all());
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
