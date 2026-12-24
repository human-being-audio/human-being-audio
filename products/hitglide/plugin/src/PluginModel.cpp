// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include "../../tools/test_signal.h"

#include <hba/core/hash.h>
#include <hba/core/note_name.h>
#include <hba/core/test_signals.h>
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

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params params = processor_.currentParams();
    for (std::size_t i = 0; i < static_cast<std::size_t>(kParamCount) && i < values.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        params[id] = clampValue(spec(id), values[i]);
    }
    return signalLevel(params);
}

hba::core::Level PluginModel::signalLevel(const Params& params) const {
    constexpr double kRate = 48000.0;
    constexpr double kBpm = 140.0;
    constexpr int kBlock = 256;
    constexpr int kWarmupBlocks = 8;       // ~43 ms to prime Live/Auto transient capture before firing
    constexpr int kMaxMeasureBlocks = 704; // ~3.75 s: covers a full 2-bar phrase plus Beat-1 release at 140 BPM
    static const auto kDrums =
        hba::core::testSignal(hba::core::TestSource::drums, kBlock * (kWarmupBlocks + kMaxMeasureBlocks), kRate, kBpm);
    // Render long enough to reach the ballistic fusion apex and Beat-1 release for the patch's phrase span.
    const double spanSec = resolvedSpanBeats(params.choice(ParamId::span)) * (60.0 / kBpm);
    const double measureSec = std::clamp(spanSec + 0.25, 0.75, 3.75);
    const int measureBlocks =
        std::min(kMaxMeasureBlocks, std::max(1, static_cast<int>(std::ceil(measureSec * kRate / kBlock))));
    const int totalBlocks = kWarmupBlocks + measureBlocks;

    auto engine = std::make_unique<Engine>();
    engine->prepare(kRate, kBlock);
    engine->setRoutes(processor_.playedRoutes());
    engine->setModCurves(processor_.curves.all());
    if (processor_.samples.hasSample())
        engine->setUserSample(processor_.samples.copySample());
    UserSample frozen;
    if (processor_.copyActiveLiveSample(frozen))
        engine->restoreFrozenLiveSample(frozen);

    std::vector<float> left(static_cast<std::size_t>(kBlock * totalBlocks)), right(left.size());
    std::vector<float> scL(left.size()), scR(left.size());
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = kDrums[i * 2];
        right[i] = kDrums[i * 2 + 1];
        scL[i] = left[i];
        scR[i] = right[i];
    }

    Params pWarm = params;
    pWarm[ParamId::fire] = 0.0f;
    pWarm[ParamId::latch] = 0.0f;
    double ppq = 0.0;
    for (int b = 0; b < kWarmupBlocks; ++b) {
        const auto at = static_cast<std::size_t>(b * kBlock);
        engine->process(pWarm, Transport{kBpm, ppq, true}, left.data() + at, right.data() + at, kBlock, scL.data() + at,
                        scR.data() + at);
        ppq += kBpm / 60.0 * kBlock / kRate;
    }

    Params pRun = params;
    pRun[ParamId::fire] = 1.0f;
    if (static_cast<TriggerMode>(pRun.choice(ParamId::trigger)) == TriggerMode::midi) {
        const int note = std::clamp(static_cast<int>(std::lround(pRun[ParamId::targetNote])), 24, 84);
        engine->noteOn(note);
    }
    const auto measureStart = static_cast<std::size_t>(kWarmupBlocks * kBlock);
    const auto measureLen = static_cast<std::size_t>(measureBlocks * kBlock);
    for (int b = kWarmupBlocks; b < totalBlocks; ++b) {
        const auto at = static_cast<std::size_t>(b * kBlock);
        engine->process(pRun, Transport{kBpm, ppq, true}, left.data() + at, right.data() + at, kBlock, scL.data() + at,
                        scR.data() + at);
        ppq += kBpm / 60.0 * kBlock / kRate;
    }
    return hba::core::measureLevel(std::span<const float>(left).subspan(measureStart, measureLen),
                                   std::span<const float>(right).subspan(measureStart, measureLen), kRate);
}

bool PluginModel::loadSampleFile(const juce::File& file) {
    if (const std::string error = processor_.samples.loadAudioFile(file); !error.empty()) {
        tell("Audio file not loaded", hba::host::toJuce(error));
        return false;
    }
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
    Params p = processor_.currentParams();
    hba::core::Fnv1a h;
    h.add(processor_.midiLearn().exportWheel(p[ParamId::macro1]));
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::fire || id == ParamId::touchPlay || id == ParamId::mixLock)
            continue;
        h.add(p.values[i]);
    }
    for (const auto& r : processor_.playedRoutes()) {
        for (const int v : {static_cast<int>(r.source), static_cast<int>(r.dest), static_cast<int>(r.via), r.map.count})
            h.add(static_cast<float>(v));
        h.add(r.amount);
        for (int i = 0; i < r.map.count; ++i) {
            const auto& pt = r.map.points[static_cast<std::size_t>(i)];
            h.add(pt.x);
            h.add(pt.y);
            h.add(pt.tension);
            h.add(static_cast<float>(pt.segment));
        }
    }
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
    const auto source = static_cast<SourceMode>(p.choice(ParamId::source));
    if (source == SourceMode::automatic || source == SourceMode::live)
        h.add(processor_.liveHitVersion());
    h.add(processor_.currentBpm());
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

BounceRequest PluginModel::bounceRequest() const {
    BounceRequest req;
    req.params = processor_.currentParams();
    req.wheel = processor_.midiLearn().exportWheel(req.params[ParamId::macro1]);
    req.routes = processor_.playedRoutes();
    req.curves = processor_.curves.all();
    req.userSample = processor_.samples.copySample();
    (void)processor_.copyActiveLiveSample(req.frozenLive);
    req.sampleRate = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    req.bpm = processor_.currentBpm();
    req.presetName = processor_.presets.currentName();
    return req;
}

void PluginModel::renderPhraseWav() {
    const std::uint64_t key = currentBounceKey();
    if (processor_.bouncer.state() == Bouncer::State::ready && processor_.bouncer.key() == key &&
        processor_.bouncer.wavFile().existsAsFile())
        return;
    if (processor_.bouncer.state() == Bouncer::State::rendering)
        return;
    if (processor_.bouncer.startWav(bounceRequest(), key))
        bounceSeenKey_ = key;
}

void PluginModel::dragPhraseWav() {
    if (dragSource_ == nullptr)
        return;
    if (wavExportStatus().ready)
        hba::host::dragExternalFile(processor_.bouncer.wavFile(), dragSource_);
    else
        renderPhraseWav();
}

void PluginModel::dragPhraseMidi() {
    if (dragSource_ == nullptr)
        return;
    const auto file = Bouncer::writeMidiClip(bounceRequest());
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
