// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include "bn/preset.h"

#include <hba/core/hash.h>
#include <hba/core/test_signals.h>
#include <hba/host/external_file_drag.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace bn {

namespace {
// Backplane's history records every parameter, Quality with them.
bool inHistory(ParamId) { return true; }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory, kRenamedFavourites) {
    refreshVisuals();
}

PluginModel::~PluginModel() = default;

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.lutCurve = processor_.matrix.lutCurve();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    if (!(processor_.matrix.lutCurve() == snapshot.lutCurve))
        processor_.matrix.setLutCurve(snapshot.lutCurve);
}

void PluginModel::set(ParamId id, float real) {
    StudioPluginModel::set(id, real);
    processor_.exporter.invalidate();
}

void PluginModel::setModCurve(int mod, const Curve& curve) {
    StudioPluginModel::setModCurve(mod, curve);
    processor_.exporter.invalidate();
}

ModRoute PluginModel::modRoute(int slot) const {
    const auto all = processor_.matrix.routes();
    return (slot >= 0 && slot < kModSlotCount) ? all[static_cast<std::size_t>(slot)] : ModRoute{};
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    auto all = processor_.matrix.routes();
    all[static_cast<std::size_t>(slot)] = route;
    processor_.matrix.setRoutes(all);
    processor_.exporter.invalidate();
}

void PluginModel::setLutCurve(const MapCurve& curve) {
    processor_.matrix.setLutCurve(curve);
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
        visuals_.rms = lastTel_.rms;
        visuals_.gainReductionDb = grDb;
        visuals_.sounding = lastTel_.sounding;
        visuals_.sampleRate = lastTel_.sampleRate;
        visuals_.osFactor = lastTel_.osFactor;
        visuals_.latencySamples = lastTel_.latencySamples;
        visuals_.laneLevel = lastTel_.laneLevel;
        visuals_.specA = lastTel_.specA;
        visuals_.specB = lastTel_.specB;
        visuals_.specC = lastTel_.specC;
        visuals_.lutProbeIn = lastTel_.lutProbeIn;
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
        visuals_.peakDbLeft = -100.0f;
        visuals_.peakDbRight = -100.0f;
    }
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= std::ssize(all))
        return false;
    Preset copy = all[static_cast<std::size_t>(index)];
    key = hba::core::Fnv1a{}(std::string_view{serialisePreset(copy)}).value();
    job = [copy = std::move(copy)]() -> std::array<float, 24> {
        std::array<float, 24> print{};
        const auto stem = (copy.category == "Neuro Bass" || copy.category == "LUT Shaper Lab")
                              ? AuditionLoop::neuroBass
                              : AuditionLoop::drumBreak;
        const auto rendered =
            renderAudition(copy.params, copy.routes, copy.curves, copy.lutCurve, stem, 24000.0, 172.0, 1, 0);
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
    constexpr int kBlock = 128, kBlocks = 188; // ~0.50 s covering STFT latency and beat transients
    static const auto kMain = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kBlocks, kRate, 172.0);
    static const auto kKey = hba::core::testSignal(hba::core::TestSource::drums, kBlock * kBlocks, kRate, 172.0);
    Params p = params;
    p[ParamId::quality] = 0.0f; // 1x Fast for quick offline level measurement
    p[ParamId::auditionLoop] = 0.0f;
    auto engine = std::make_unique<Engine>();
    engine->setParams(p);
    engine->prepare(kRate, kBlock);
    engine->setRoutes(processor_.matrix.routes());
    engine->setModCurves(processor_.curves.all());
    engine->setLutCurve(processor_.matrix.lutCurve());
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

std::string PluginModel::macroName(int k) const {
    const auto names = processor_.matrix.macroNames();
    return names[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))];
}

void PluginModel::setMacroName(int k, const std::string& name) {
    const auto idx = static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1));
    auto names = processor_.matrix.macroNames();
    if (names[idx] == name)
        return;
    recordUndoBoundary();
    names[idx] = name;
    processor_.matrix.setMacroNames(names);
}

void PluginModel::bounceExport() {
    ExportRequest req;
    req.params = processor_.currentParams();
    req.params[ParamId::quality] =
        static_cast<float>(processor_.renderQuality.played(req.params.choice(ParamId::quality), true));
    req.routes = processor_.matrix.routes();
    req.curves = processor_.curves.all();
    req.lutCurve = processor_.matrix.lutCurve();
    req.sampleRate = processor_.currentSampleRate();
    req.bpm = processor_.currentBpm();
    req.bars = 2;
    processor_.exporter.start(req, juce::String(processor_.presets.currentName()));
}

void PluginModel::dragExportedFile() {
    const auto file = processor_.exporter.readyFile();
    if (file.existsAsFile())
        hba::host::dragExternalFile(file, dragSource_);
    else
        bounceExport();
}

} // namespace bn
