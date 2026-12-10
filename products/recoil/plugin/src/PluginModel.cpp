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

constexpr double kExportSettleMs = 180.0;
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory) { refreshVisuals(); }

PluginModel::~PluginModel() { *alive_ = false; }

void PluginModel::refreshVisuals() {
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));
    keepBounceCurrent();
    invalidateRest();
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

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    auto held = snapshot;
    if (get(ParamId::mixLock) >= 0.5f) // Mix Lock holds the mix where it is
        held.params[static_cast<std::size_t>(ParamId::mix)] = get(ParamId::mix);
    StudioPluginModel::applySnapshot(held);
}

} // namespace rc
