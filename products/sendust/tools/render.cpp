// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// rm-render: offline preset renderer and canonical JSON formatter for Sendust.
#include "rm/engine.h"
#include "rm/preset.h"
#include "test_signal.h"

#include <hba/core/test_signals.h>
#include <hba/core/wav.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

int main(int argc, char** argv) {
    std::string presetPath;
    std::string outPath;
    std::string canonPath;
    std::string source = "dub";
    double seconds = 3.0;
    double bpm = 172.0;
    double sr = 48000.0;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--preset" && i + 1 < argc)
            presetPath = argv[++i];
        else if (a == "--out" && i + 1 < argc)
            outPath = argv[++i];
        else if (a == "--canon" && i + 1 < argc)
            canonPath = argv[++i];
        else if (a == "--seconds" && i + 1 < argc)
            seconds = std::atof(argv[++i]);
        else if (a == "--bpm" && i + 1 < argc)
            bpm = std::atof(argv[++i]);
        else if (a == "--sr" && i + 1 < argc)
            sr = std::atof(argv[++i]);
        else if (a == "--source" && i + 1 < argc)
            source = argv[++i];
    }

    if (!canonPath.empty()) {
        const auto text = readFile(canonPath);
        const auto preset = rm::fromJson(text);
        if (!preset) {
            std::fprintf(stderr, "rm-render: failed to parse %s\n", canonPath.c_str());
            return 2;
        }
        std::ofstream out(canonPath, std::ios::binary | std::ios::trunc);
        out << rm::toJson(*preset);
        return out.good() ? 0 : 2;
    }

    if (outPath.empty()) {
        std::fprintf(
            stderr,
            "usage: rm-render --preset FILE --out WAV [--source dub|mix|bass|drums|noise] [--seconds S] [--bpm B]\n"
            "       rm-render --canon FILE\n");
        return 2;
    }

    rm::Preset preset;
    if (!presetPath.empty()) {
        const auto parsed = rm::fromJson(readFile(presetPath));
        if (!parsed) {
            std::fprintf(stderr, "rm-render: failed to load preset %s\n", presetPath.c_str());
            return 2;
        }
        preset = *parsed;
    }

    const int numSamples = std::max(256, static_cast<int>(std::lround(seconds * sr)));
    std::vector<float> left, right;
    if (source == "dub") {
        rm::tools::renderTestSignal(left, right, numSamples, sr, bpm);
    } else {
        hba::core::TestSource signal{};
        if (!hba::core::parseTestSource(source, signal)) {
            std::fprintf(stderr, "rm-render: unknown source %s\n", source.c_str());
            return 2;
        }
        const auto samples = hba::core::testSignal(signal, numSamples, sr, bpm);
        for (std::size_t i = 0; i < samples.size(); i += 2) {
            left.push_back(samples[i]);
            right.push_back(samples[i + 1]);
        }
    }

    rm::Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(preset.routes);
    engine.setModCurves(preset.curves);

    const double qPerSample = bpm / 60.0 / sr;
    for (int pos = 0; pos < numSamples; pos += 256) {
        const int n = std::min(256, numSamples - pos);
        const rm::Transport tr{bpm, static_cast<double>(pos) * qPerSample, true};
        engine.process(preset.params, tr, left.data() + pos, right.data() + pos, n);
    }

    std::vector<float> interleaved(static_cast<std::size_t>(numSamples) * 2u);
    for (int i = 0; i < numSamples; ++i) {
        interleaved[static_cast<std::size_t>(i) * 2u] = left[static_cast<std::size_t>(i)];
        interleaved[static_cast<std::size_t>(i) * 2u + 1u] = right[static_cast<std::size_t>(i)];
    }
    return hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(sr)) ? 0 : 2;
}
