// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/test_signals.h>
#include <hba/host/external_file_drag.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace cd {

namespace {
// Session/monitoring settings stay out of Undo and A/B so restoring sound never forces a Quality re-prepare.
bool inHistory(ParamId id) noexcept {
    return id != ParamId::quality && id != ParamId::auditionScene && id != ParamId::monitorTrigger;
}
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory) {
    processor.discardMeterPeaks();
    refreshVisuals();
}

PluginModel::~PluginModel() = default;

void PluginModel::set(ParamId id, float real) {
    StudioPluginModel::set(id, real);
    processor_.exporter.invalidate();
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    StudioPluginModel::setModRoute(slot, route);
    processor_.exporter.invalidate();
}

void PluginModel::setModCurve(int mod, const Curve& curve) {
    StudioPluginModel::setModCurve(mod, curve);
    processor_.exporter.invalidate();
}

void PluginModel::refreshVisuals() {
    if (processor_.hasLiveTelemetry()) {
        lastTel_ = processor_.readTelemetry();
        float pL = lastTel_.outPeakL;
        float pR = lastTel_.outPeakR;
        float grDb = lastTel_.gainReductionDb;
        processor_.consumeMeterPeaks(pL, pR, grDb);
        visuals_.peakDbLeft = hba::ui::linearToDb(pL);
        visuals_.peakDbRight = hba::ui::linearToDb(pR);
        visuals_.gainReductionDb = grDb;
        visuals_.sounding = lastTel_.sounding;
        visuals_.keyActive = lastTel_.keyActive;
        visuals_.sampleRate = lastTel_.sampleRate;
        visuals_.osFactor = lastTel_.osFactor;
        visuals_.latencySamples = lastTel_.latencySamples;

        visuals_.barkMain = lastTel_.barkMain;
        visuals_.barkKey = lastTel_.barkKey;
        visuals_.barkGainDb = lastTel_.barkGainDb;
        visuals_.barkPart = lastTel_.barkPart;
        visuals_.barkCollision = lastTel_.barkCollision;

        visuals_.rawPhaseErrDeg = lastTel_.rawPhaseErrDeg;
        visuals_.lockedPhaseErrDeg = lastTel_.lockedPhaseErrDeg;
        visuals_.subCoherence = lastTel_.subCoherence;
        visuals_.collisionPeak = lastTel_.collisionPeak;

        visuals_.peerActive = lastTel_.peerActive;
        visuals_.peerRole = lastTel_.peerRole;
        visuals_.peerRms = lastTel_.peerRms;

        visuals_.modPhases = lastTel_.modPhases;
        visuals_.modTimes = lastTel_.modTimes;
        visuals_.modClocks = lastTel_.modClocks;
        visuals_.sourceValues = lastTel_.sourceValues;
        visuals_.playedDests = lastTel_.playedDests;
    } else {
        visuals_.sampleRate = processor_.currentSampleRate();
        visuals_.osFactor = oversampleFactorFor(processor_.currentParams());
        visuals_.latencySamples = processor_.getLatencySamples();
        visuals_.sounding = false;
        visuals_.keyActive = false;
        visuals_.peakDbLeft = -100.0f;
        visuals_.peakDbRight = -100.0f;
    }
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= std::ssize(all))
        return false;
    Preset copy = all[static_cast<std::size_t>(index)];
    key = static_cast<std::uint64_t>(std::hash<std::string>{}(serialisePreset(copy)));
    job = [copy = std::move(copy)]() -> std::array<float, 24> {
        std::array<float, 24> print{};
        AuditionScene scene = AuditionScene::kickSub;
        if (copy.category == "Stereo Parting" || copy.category == "Vocal & Lead Pocket" ||
            copy.category == "Voice & Keys")
            scene = AuditionScene::vocalPad;
        else if (copy.category == "STN & Drum Glue" || copy.category == "Snare & Synth")
            scene = AuditionScene::snareSynth;
        else if (copy.category == "Sympathetic Magnet" || copy.category == "Master Bus Field" ||
                 copy.category == "Break & Reese")
            scene = AuditionScene::breakReese;
        const auto rendered = renderAudition(copy.params, copy.routes, copy.curves, scene, 24000.0, 136.0, 1, 0, false);
        const int n = static_cast<int>(rendered.left.size());
        if (n < 24)
            return print;
        float maxV = 1.0e-5f;
        for (int b = 0; b < 24; ++b) {
            const int a0 = (b * n) / 24;
            const int a1 = std::max(a0 + 1, ((b + 1) * n) / 24);
            double acc = 0.0;
            for (int i = a0; i < a1; ++i)
                acc += static_cast<double>(rendered.left[static_cast<std::size_t>(i)]) *
                           rendered.left[static_cast<std::size_t>(i)] +
                       static_cast<double>(rendered.right[static_cast<std::size_t>(i)]) *
                           rendered.right[static_cast<std::size_t>(i)];
            print[static_cast<std::size_t>(b)] =
                static_cast<float>(std::sqrt(acc / static_cast<double>(2 * (a1 - a0))));
            maxV = std::max(maxV, print[static_cast<std::size_t>(b)]);
        }
        for (float& v : print)
            v = std::clamp(v / maxV, 0.05f, 1.0f);
        return print;
    };
    return true;
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params params = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        params[id] = clampValue(spec(id), values[i]);
    }
    return signalLevel(params);
}

hba::core::Level PluginModel::signalLevel(const Params& params) const {
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 128, kBlocks = 188; // ~0.50 s, covering STFT latency and beat transients
    static const auto kMain = hba::core::testSignal(hba::core::TestSource::bass, kBlock * kBlocks, kRate, 172.0);
    static const auto kKey = hba::core::testSignal(hba::core::TestSource::drums, kBlock * kBlocks, kRate, 172.0);
    Params p = params;
    p[ParamId::quality] = 0.0f; // 1x Fast for quick offline level measurement
    p[ParamId::auditionScene] = 0.0f;
    p[ParamId::monitorTrigger] = 0.0f;
    p[ParamId::deltaListen] = 0.0f;
    // Never publish offline probes into the live FieldBusRegistry, and feed Peer-triggered patches through Sidechain.
    p[ParamId::peerSendBus] = 0.0f;
    if (p.choice(ParamId::triggerSource) >= static_cast<int>(TriggerSource::peer1))
        p[ParamId::triggerSource] = static_cast<float>(TriggerSource::sidechain);
    auto engine = std::make_unique<Engine>();
    engine->setParams(p);
    engine->prepare(kRate, kBlock);
    engine->setRoutes(processor_.playedRoutes());
    engine->setModCurves(processor_.curves.all());
    std::vector<float> inL(static_cast<std::size_t>(kBlock * kBlocks)), inR(inL.size());
    std::vector<float> scL(inL.size()), scR(inL.size());
    std::vector<float> outL(inL.size()), outR(inL.size());
    for (std::size_t i = 0; i < inL.size(); ++i) {
        inL[i] = kMain[i * 2];
        inR[i] = kMain[i * 2 + 1];
        scL[i] = kKey[i * 2];
        scR[i] = kKey[i * 2 + 1];
    }
    double ppq = 0.0;
    const MidiState midi{};
    for (int b = 0; b < kBlocks; ++b) {
        const auto at = static_cast<std::size_t>(b * kBlock);
        engine->process(inL.data() + at, inR.data() + at, outL.data() + at, outR.data() + at, kBlock,
                        TransportState{172.0, ppq, true, true}, midi, scL.data() + at, scR.data() + at);
        ppq += 172.0 / 60.0 * kBlock / kRate;
    }
    return hba::core::measureLevel(outL, outR, kRate);
}

ExportRequest PluginModel::exportRequest() const {
    ExportRequest req;
    req.params = processor_.currentParams();
    req.params[ParamId::quality] =
        static_cast<float>(processor_.renderQuality.played(req.params.choice(ParamId::quality), true));
    req.routes = processor_.playedRoutes();
    req.curves = processor_.curves.all();
    req.sampleRate = processor_.currentSampleRate();
    req.bpm = processor_.currentBpm();
    req.bars = 2;
    return req;
}

// A file is ready while it is of what plays now, whatever moved since: the host's automation or tempo does not come
// through the model.
ui::ExportState PluginModel::exportState() const {
    const auto state = processor_.exporter.state();
    return state == ui::ExportState::ready && processor_.exporter.request() != exportRequest() ? ui::ExportState::idle
                                                                                               : state;
}

void PluginModel::bounceExport() {
    processor_.exporter.start(exportRequest(), juce::String(processor_.presets.currentName()));
}

void PluginModel::dragExportedFile() {
    const auto file = processor_.exporter.readyFile();
    if (exportState() == ui::ExportState::ready && file.existsAsFile())
        hba::host::dragExternalFile(file, dragSource_);
    else
        bounceExport();
}

} // namespace cd
