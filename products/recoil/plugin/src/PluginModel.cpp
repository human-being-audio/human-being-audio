// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include "../../tools/test_signal.h"

#include <hba/core/hash.h>
#include <hba/core/note_name.h>
#include <hba/host/external_file_drag.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rc {

namespace {
bool inHistory(ParamId id) { return id != ParamId::mixLock && id != ParamId::fire && id != ParamId::touchPlay; }

std::int64_t nowMs() { return static_cast<std::int64_t>(juce::Time::currentTimeMillis()); }
constexpr double kExportSettleMs = 180.0;
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        params_[i] = processor_.state.getParameter(toJuce(kParams[i].key));
        jassert(params_[i] != nullptr);
    }
    readMatrix();
    refreshVisuals();
}

PluginModel::~PluginModel() { *alive_ = false; }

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

void PluginModel::readMatrix() {
    routesRevision_ = processor_.modulation.revision();
    routes_ = processor_.routes();
    names_ = processor_.macroNames();
}

void PluginModel::refreshVisuals() {
    if (processor_.modulation.revision() != routesRevision_)
        readMatrix();
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));
    keepBounceCurrent();
    invalidateRest();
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
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset preset = all[static_cast<std::size_t>(index)];
    key = std::hash<std::string>{}(serialisePreset(preset));
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 94;
        const int total = kBlock * kBlocks;
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        std::vector<float> left, right;
        tools::renderTestStimulus("break", 140.0, kRate, total, left, right);
        Params p = preset.params;
        p[ParamId::fire] = 1.0f;
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(p, Transport{140.0, ppq, true}, left.data() + at, right.data() + at, kBlock);
            ppq += 140.0 / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}

std::vector<ui::PresetInfo> PluginModel::presets() const {
    std::vector<ui::PresetInfo> result;
    for (const auto& preset : processor_.presets.all())
        result.push_back({preset.name, preset.category});
    return result;
}

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.presets.load(index);
    readMatrix();
    processor_.bouncer.invalidate();
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
    readMatrix();
    processor_.bouncer.invalidate();
}

void PluginModel::savePreset() {
    saveDialog_.open(processor_.presets.currentName(),
                     [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); });
}

bool PluginModel::loadSampleFile(const juce::File& file) {
    if (!processor_.samples.loadAudioFile(file))
        return false;
    begin(ParamId::source);
    set(ParamId::source, static_cast<float>(SourceMode::sample));
    end(ParamId::source);
    processor_.bouncer.invalidate();
    processor_.auditionHit();
    return true;
}

void PluginModel::browseUserSample() {
    const auto alive = alive_;
    processor_.samples.browseLoadAsync([this, alive](const juce::File& file) {
        if (*alive)
            loadSampleFile(file);
    });
}

void PluginModel::clearUserSample() {
    processor_.samples.clear();
    if (static_cast<SourceMode>(static_cast<int>(std::lround(get(ParamId::source)))) == SourceMode::sample) {
        begin(ParamId::source);
        set(ParamId::source, static_cast<float>(SourceMode::automatic));
        end(ParamId::source);
    }
    processor_.bouncer.invalidate();
}

void PluginModel::pinLiveCapture() {
    if (!processor_.pinLiveCapture())
        return;
    begin(ParamId::source);
    set(ParamId::source, static_cast<float>(SourceMode::sample));
    end(ParamId::source);
    processor_.bouncer.invalidate();
    processor_.auditionHit();
}

std::uint64_t PluginModel::currentBounceKey() const {
    const Params p = processor_.currentParams();
    hba::core::Fnv1a h;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::fire || id == ParamId::touchPlay || id == ParamId::mixLock)
            continue;
        h.add(p.values[i]);
    }
    h.add(static_cast<float>(processor_.modulation.revision()));
    for (const auto& c : processor_.curves.all()) {
        h.add(static_cast<float>(c.count));
        for (int i = 0; i < c.count; ++i) {
            const auto& pt = c.points[static_cast<std::size_t>(i)];
            h.add(pt.x);
            h.add(pt.y);
            h.add(pt.tension);
            h.add(static_cast<float>(pt.segment));
        }
    }
    h.add(static_cast<float>(processor_.samples.version()));
    h.add(static_cast<float>(std::round(processor_.currentBpm() * 10.0)));
    h.add(static_cast<float>(processor_.getSampleRate()));
    return h.value();
}

void PluginModel::keepBounceCurrent() {
    auto& b = processor_.bouncer;
    const auto st = b.state();
    if (st != Bouncer::State::ready && st != Bouncer::State::rendering)
        return;
    const std::uint64_t key = currentBounceKey();
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (key != bounceSeenKey_) {
        bounceSeenKey_ = key;
        bounceSeenAtMs_ = now;
    }
    if (key != b.key() && now - bounceSeenAtMs_ >= kExportSettleMs)
        b.invalidate();
}

hba::kit::DragOut::Status PluginModel::wavExportStatus() const {
    const auto st = processor_.bouncer.state();
    const bool fresh = (st == Bouncer::State::ready) && (processor_.bouncer.key() == currentBounceKey()) &&
                       processor_.bouncer.wavFile().existsAsFile();
    const int note = static_cast<int>(std::lround(get(ParamId::targetNote)));
    std::string detail =
        hba::core::midiNoteName(note, false) + " · " +
        std::string(choices::span[static_cast<std::size_t>(std::clamp(static_cast<int>(std::lround(get(ParamId::span))),
                                                                      0, static_cast<int>(choices::span.size()) - 1))]);
    return {fresh, st == Bouncer::State::rendering, st == Bouncer::State::failed, std::move(detail)};
}

void PluginModel::renderPhraseWav() {
    const std::uint64_t key = currentBounceKey();
    if (processor_.bouncer.state() == Bouncer::State::ready && processor_.bouncer.key() == key &&
        processor_.bouncer.wavFile().existsAsFile())
        return;
    if (processor_.bouncer.state() == Bouncer::State::rendering)
        return;
    BounceRequest req;
    req.params = processor_.currentParams();
    req.routes = processor_.routes();
    req.curves = processor_.curves.all();
    req.userSample = processor_.samples.copySample();
    (void)processor_.copyActiveLiveSample(req.frozenLive);
    req.sampleRate = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    req.bpm = processor_.currentBpm();
    req.presetName = processor_.presets.currentName();
    if (processor_.bouncer.startWav(req, key))
        bounceSeenKey_ = key;
}

void PluginModel::dragPhraseWav() {
    if (dragSource_ == nullptr)
        return;
    const auto file = processor_.bouncer.wavFile();
    if (!file.existsAsFile()) {
        renderPhraseWav();
        return;
    }
    hba::host::dragExternalFile(file, dragSource_);
}

void PluginModel::dragPhraseMidi() {
    if (dragSource_ == nullptr)
        return;
    const auto file =
        Bouncer::writeMidiClip(processor_.currentParams(), processor_.currentBpm(), processor_.presets.currentName());
    if (file.existsAsFile())
        hba::host::dragExternalFile(file, dragSource_);
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (!inHistory(static_cast<ParamId>(i)))
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParams[i].def;
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.routes();
    s.macroNames = processor_.macroNames();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    const bool mixLocked = get(ParamId::mixLock) >= 0.5f;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (!inHistory(id) || params_[i] == nullptr)
            continue;
        if (mixLocked && id == ParamId::mix)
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
    if (!snapshot.presetName.empty() && processor_.presets.currentName() != snapshot.presetName)
        processor_.presets.setCurrentName(snapshot.presetName);
    readMatrix();
    applyingSnapshot_ = false;
    processor_.bouncer.invalidate();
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

} // namespace rc
