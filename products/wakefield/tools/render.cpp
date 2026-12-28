// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI renderer for Wakefield: drives wk_engine with native GPU compute (or exact CPU fallback).
#include "wk/engine.h"
#include "wk/gpu_backend.h"
#include "wk/preset.h"

#include <hba/core/preset_canon.h>
#include <hba/core/test_signals.h>
#include <hba/core/wav.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeStereoWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R, double sr) {
    std::vector<float> inter(L.size() * 2);
    for (std::size_t i = 0; i < L.size(); ++i) {
        inter[i * 2] = L[i];
        inter[i * 2 + 1] = R[i];
    }
    hba::core::writeWavFloat(path, inter, 2, static_cast<int>(std::lround(sr)));
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::string_view(argv[1]) == "--canon")
        return hba::core::canonicalisePresets(std::span(argv, static_cast<std::size_t>(argc)).subspan(2),
                                              wk::parsePreset, wk::serialisePreset, wk::kParams);

    std::string presetPath, outPath, dryOutPath, inPath, sourceName = "mix";
    double bpm = 128.0;
    double sr = 48000.0;
    int bars = 2;
    bool forceCpu = false;
    bool strikeStart = true;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (arg == "--preset")
            presetPath = next();
        else if (arg == "--out")
            outPath = next();
        else if (arg == "--dry-out")
            dryOutPath = next();
        else if (arg == "--in")
            inPath = next();
        else if (arg == "--source")
            sourceName = next();
        else if (arg == "--bpm")
            bpm = std::stod(next());
        else if (arg == "--sr")
            sr = std::stod(next());
        else if (arg == "--bars")
            bars = std::max(1, std::stoi(next()));
        else if (arg == "--cpu")
            forceCpu = true;
        else if (arg == "--no-strike")
            strikeStart = false;
    }

    if (outPath.empty()) {
        std::fprintf(stderr, "Usage: wk-render --preset file.json --out out.wav [--in in.wav] [--cpu]\n");
        return 1;
    }

    wk::Preset preset;
    if (!presetPath.empty()) {
        std::string err;
        const auto parsed = wk::parsePreset(readFile(presetPath), &err);
        if (!parsed) {
            std::fprintf(stderr, "Failed to parse preset %s: %s\n", presetPath.c_str(), err.c_str());
            return 1;
        }
        preset = *parsed;
    }

    std::vector<float> L, R;
    if (!inPath.empty()) {
        const auto wav = hba::core::readWav(inPath);
        if (!wav || wav->interleaved.empty() || wav->channels <= 0) {
            std::fprintf(stderr, "Failed to read WAV %s\n", inPath.c_str());
            return 1;
        }
        sr = static_cast<double>(wav->sampleRate);
        const auto ch = static_cast<std::size_t>(wav->channels);
        const std::size_t frames = wav->interleaved.size() / ch;
        L.resize(frames);
        R.resize(frames);
        for (std::size_t i = 0; i < frames; ++i) {
            L[i] = wav->interleaved[i * ch];
            R[i] = wav->interleaved[i * ch + (ch > 1 ? 1u : 0u)];
        }
    } else if (sourceName == "silence") {
        const int frames = static_cast<int>(std::lround(bars * 4.0 * 60.0 / bpm * sr));
        L.assign(static_cast<std::size_t>(frames), 0.0f);
        R.assign(static_cast<std::size_t>(frames), 0.0f);
    } else {
        const auto src = sourceName == "bass" ? hba::core::TestSource::bass : hba::core::TestSource::mix;
        const int frames = static_cast<int>(std::lround(bars * 4.0 * 60.0 / bpm * sr));
        const auto inter = hba::core::testSignal(src, frames, sr, bpm);
        L.resize(static_cast<std::size_t>(frames));
        R.resize(static_cast<std::size_t>(frames));
        for (int i = 0; i < frames; ++i) {
            L[static_cast<std::size_t>(i)] = inter[static_cast<std::size_t>(i * 2)];
            R[static_cast<std::size_t>(i)] = inter[static_cast<std::size_t>(i * 2 + 1)];
        }
    }

    if (!dryOutPath.empty())
        writeStereoWav(dryOutPath, L, R, sr);

    const int qIdx = preset.params.choice(wk::ParamId::quality);
    const int gridN = wk::kGridSizes[static_cast<std::size_t>(std::clamp(qIdx, 0, 4))];
    auto backend = wk::createComputeBackend(forceCpu || preset.params.choice(wk::ParamId::computeMode) == 1);
    if (!backend || !backend->prepare(gridN, wk::kGpuBatchSize)) {
        backend = wk::createCpuComputeBackend();
        backend->prepare(gridN, wk::kGpuBatchSize);
    }

    wk::Engine engine;
    engine.prepare(sr, wk::kGpuBatchSize, gridN);
    engine.setBackendInfo(backend->kind());
    engine.setExecutionMode(wk::ExecutionMode::externalPump);
    engine.setModCurves(preset.curves);
    engine.setRoutes(preset.routes);
    if (strikeStart)
        engine.triggerStrike(1.6f);

    const int latency = engine.latencySamples();
    const int tail = static_cast<int>(std::ceil(sr * 1.5));
    L.resize(L.size() + static_cast<std::size_t>(tail + latency), 0.0f);
    R.resize(R.size() + static_cast<std::size_t>(tail + latency), 0.0f);

    const int total = static_cast<int>(L.size());
    const double qps = bpm / (60.0 * sr);
    float peak = 0.0f;
    float maxMach = 0.0f;
    wk::BatchJob job{};
    for (int off = 0; off < total; off += wk::kGpuBatchSize) {
        const int count = std::min(wk::kGpuBatchSize, total - off);
        engine.process(preset.params, {bpm, qps * off, true}, L.data() + off, R.data() + off, count);
        while (engine.fetchBatchJob(job)) {
            backend->processBatch(job);
            engine.publishBatchResult(job);
        }
        peak = std::max({peak, engine.telemetry().outPeakL, engine.telemetry().outPeakR});
        maxMach = std::max(maxMach, engine.telemetry().machNumber);
    }

    L.erase(L.begin(), L.begin() + latency);
    R.erase(R.begin(), R.begin() + latency);
    writeStereoWav(outPath, L, R, sr);
    std::printf("Rendered %s (%d frames, %.0f Hz, %d^2 on %s, peak %.3f, maxMach %.2f)\n", outPath.c_str(),
                total - latency, sr, gridN, backend->deviceName().c_str(), peak, maxMach);
    return 0;
}
