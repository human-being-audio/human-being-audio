// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI renderer for Peak Mantle presets: used by macro_audit.py, web audio demo rendering,
// and empirical listening checks.
#include "cr/engine.h"
#include "cr/preset.h"
#include "test_signal.h"

#include <hba/core/wav.h>
#include <hba/dsp/bark_masking.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

void usage() {
    std::cerr << "usage: cr-render [--preset FILE] [--out FILE] [--signal mix|drums|bass|vocal]\n"
                 "                 [--seconds S] [--sr RATE] [--bpm BPM] [--macro1..macro8 V]\n"
                 "                 [--dry] [--stats]\n";
}

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    if (!in)
        return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

int main(int argc, char** argv) {
    std::string presetPath;
    std::string outPath = "out.wav";
    std::string signalKind = "mix";
    double seconds = 4.0;
    double sampleRate = 48000.0;
    double bpm = 172.0;
    bool dryOnly = false;
    bool printStats = false;
    std::array<std::optional<float>, cr::kMacroCount> macroOverrides{};

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto nextVal = [&]() -> std::string {
            if (i + 1 >= argc) {
                usage();
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--preset")
            presetPath = nextVal();
        else if (arg == "--out")
            outPath = nextVal();
        else if (arg == "--signal")
            signalKind = nextVal();
        else if (arg == "--seconds")
            seconds = std::clamp(std::stod(nextVal()), 0.25, 30.0);
        else if (arg == "--sr")
            sampleRate = std::clamp(std::stod(nextVal()), 22050.0, 192000.0);
        else if (arg == "--bpm")
            bpm = std::clamp(std::stod(nextVal()), 40.0, 260.0);
        else if (arg == "--dry")
            dryOnly = true;
        else if (arg == "--stats")
            printStats = true;
        else if (arg.rfind("--macro", 0) == 0 && arg.size() == 8 && arg[7] >= '1' && arg[7] <= '8') {
            const int idx = arg[7] - '1';
            macroOverrides[static_cast<std::size_t>(idx)] = std::clamp(std::stof(nextVal()), 0.0f, 1.0f);
        } else if (arg == "--help" || arg == "-h") {
            usage();
            return 0;
        } else {
            std::cerr << "unknown option: " << arg << "\n";
            usage();
            return 2;
        }
    }

    cr::Preset preset{};
    if (!presetPath.empty()) {
        const std::string text = readFile(presetPath);
        if (text.empty()) {
            std::cerr << "could not read preset: " << presetPath << "\n";
            return 1;
        }
        std::string err;
        auto parsed = cr::parsePreset(text, &err);
        if (!parsed) {
            std::cerr << "preset parse error: " << err << "\n";
            return 1;
        }
        preset = std::move(*parsed);
    }

    for (int m = 0; m < cr::kMacroCount; ++m) {
        if (macroOverrides[static_cast<std::size_t>(m)])
            preset.params.set(cr::macroParam(m), *macroOverrides[static_cast<std::size_t>(m)]);
    }

    auto buf = cr::tools::makeTestSignal(signalKind, seconds, sampleRate, bpm);
    const int totalSamples = static_cast<int>(buf.left.size());

    if (!dryOnly) {
        cr::Engine engine;
        constexpr int kBlock = 256;
        engine.prepare(sampleRate, kBlock);
        engine.setRoutes(preset.routes);
        engine.setModCurves(preset.curves);

        cr::Transport transport{};
        transport.bpm = bpm;
        transport.playing = true;

        // Warm up filters/meters silently before rendering audio.
        for (int pos = 0; pos < totalSamples; pos += kBlock) {
            const int n = std::min(kBlock, totalSamples - pos);
            transport.ppq = (static_cast<double>(pos) / sampleRate) * (bpm / 60.0);
            engine.process(preset.params, transport, buf.left.data() + pos, buf.right.data() + pos, n);
        }
    }

    std::vector<float> interleaved(static_cast<std::size_t>(totalSamples) * 2);
    float peak = 0.0f;
    for (int i = 0; i < totalSamples; ++i) {
        const auto ui = static_cast<std::size_t>(i);
        const float l = std::clamp(buf.left[ui], -1.0f, 1.0f);
        const float r = std::clamp(buf.right[ui], -1.0f, 1.0f);
        interleaved[ui * 2] = l;
        interleaved[ui * 2 + 1] = r;
        peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
    }

    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(std::lround(sampleRate)))) {
        std::cerr << "could not write output: " << outPath << "\n";
        return 1;
    }

    if (printStats) {
        const double lufs =
            hba::dsp::LoudnessMeter::measureIntegratedLufs(buf.left.data(), buf.right.data(), totalSamples, sampleRate);
        const double tp = hba::dsp::stereoTruePeak(interleaved);
        const double pkDb = hba::dsp::gainToDb(std::max(static_cast<double>(peak), 1.0e-9));
        const double tpDb = hba::dsp::gainToDb(std::max(tp, 1.0e-9));
        std::printf("peak=%.2f dBFS  truePeak=%.2f dBTP  LUFS=%.2f  PLR=%.2f dB\n", pkDb, tpDb, lufs, tpDb - lufs);
    }
    return 0;
}
