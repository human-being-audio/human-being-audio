// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI renderer for Timeslip: drives tl_engine over built-in signals or WAV input for audits & verification.
#include "tl/engine.h"
#include "tl/preset.h"
#include "tl/shape_banks.h"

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
#include <string_view>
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

void printUsage(FILE* stream) {
    std::fprintf(stream, "Usage: tl-render --preset file.json --out out.wav [--in in.wav] [--dry-out dry.wav]\n"
                         "                 [--source mix|bass] [--bpm 128] [--sr 48000] [--bars 2] [--slot N]\n"
                         "       tl-render --bank 1..8\n"
                         "       tl-render --canon preset1.json [preset2.json ...]\n");
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage(stdout);
            return 0;
        }
    }
    if (argc == 3 && std::string_view(argv[1]) == "--bank") {
        const std::string_view number(argv[2]);
        if (number.size() != 1 || number.front() < '1' || number.front() >= '1' + tl::kShapeBanks)
            return 1;
        tl::SlotBank slots{};
        for (int i = 0; i < tl::kSlotCount; ++i) {
            auto& slot = slots[static_cast<std::size_t>(i)];
            const int index = (number.front() - '1') * tl::kShapesPerBank + i;
            slot.name.assign(tl::shapeName(false, index));
            slot.timeCurve = tl::bankShape(false, index);
            slot.gateCurve = tl::bankShape(true, index);
        }
        std::puts(tl::serialiseSlotBank(slots).c_str());
        return 0;
    }
    if (argc >= 3 && std::string_view(argv[1]) == "--canon")
        return hba::core::canonicalisePresets(std::span(argv, static_cast<std::size_t>(argc)).subspan(2),
                                              tl::parsePreset, tl::serialisePreset, tl::kParams);

    std::string presetPath, outPath, dryOutPath, inPath, sourceName = "mix";
    double bpm = 128.0;
    double sr = 48000.0;
    int bars = 2;
    int slotOverride = -1;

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
        else if (arg == "--slot")
            slotOverride = std::stoi(next());
        else {
            std::fprintf(stderr, "Unknown option: %s\n", arg.c_str());
            printUsage(stderr);
            return 1;
        }
    }

    if (outPath.empty()) {
        printUsage(stderr);
        return 1;
    }

    tl::Preset preset;
    if (!presetPath.empty()) {
        std::string err;
        const auto parsed = tl::parsePreset(readFile(presetPath), &err);
        if (!parsed) {
            std::fprintf(stderr, "Failed to parse preset %s: %s\n", presetPath.c_str(), err.c_str());
            return 1;
        }
        preset = *parsed;
    }

    if (slotOverride >= 0 && slotOverride < tl::kSlotCount)
        preset.params.set(tl::ParamId::slot, static_cast<float>(slotOverride));
    // Audition the active slot continuously in offline render even if the preset defaults to Hold/Latch/One-Shot.
    preset.params.set(tl::ParamId::playMode, 0.0f);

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

    tl::Engine engine;
    const int factor = tl::kQualityFactors[static_cast<std::size_t>(preset.params.choice(tl::ParamId::quality))];
    engine.prepare(sr, factor);
    engine.setModCurves(preset.curves);
    engine.setRoutes(preset.routes);
    engine.setSlots(preset.slots);

    const int latency = engine.latencySamples();
    const int sourceFrames = static_cast<int>(L.size());
    L.resize(static_cast<std::size_t>(sourceFrames + latency), 0.0f);
    R.resize(static_cast<std::size_t>(sourceFrames + latency), 0.0f);
    const int total = static_cast<int>(L.size());
    const double qps = bpm / (60.0 * sr);
    float peak = 0.0f;
    for (int off = 0; off < total; off += 256) {
        const int n = std::min(256, total - off);
        engine.process(preset.params, {bpm, qps * static_cast<double>(off), true}, L.data() + off, R.data() + off, n);
        peak = std::max(peak, std::max(engine.telemetry().outPeakL, engine.telemetry().outPeakR));
    }

    L.erase(L.begin(), L.begin() + latency);
    R.erase(R.begin(), R.begin() + latency);
    writeStereoWav(outPath, L, R, sr);
    std::printf("Rendered %s (%d frames, %.0f Hz, peak %.3f)\n", outPath.c_str(), sourceFrames, sr, peak);
    return 0;
}
