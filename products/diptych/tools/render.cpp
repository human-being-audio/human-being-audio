// SPDX-License-Identifier: AGPL-3.0-or-later
// Offline renderer for Diptych presets -> 48 kHz float WAV, for listening, the macro audit
// (.claude/skills/hba-preset-macros), the library's fingerprints and quantitative checks.
//
//   dp-render --preset P.json --out W.wav [--seconds 4] [--bpm 172] [--source mix|bass|drums|noise] [--note N]
//             [--os 4]
//       The preset (macro1..8 read from it) played over the built-in test material (tools/test_signal.h), the
//       transport playing from bar 1, the level exactly as the engine plays it. --note holds a MIDI note
//       throughout (for presets that track the played note).
//   dp-render --canon P.json [Q.json ...]
//       Rewrites each preset as Diptych itself writes it (every parameter, in order, values as they read back), so
//       a preset edited by hand or by a script is checked and put in the form the tests hold the bank to.
#include "dp/engine.h"
#include "dp/preset.h"
#include "test_signal.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::ostringstream text;
    text << in.rdbuf();
    return in ? text.str() : std::string{};
}

int canon(int argc, char** argv) {
    int bad = 0;
    for (int i = 2; i < argc; ++i) {
        const std::string path = argv[i];
        const std::string before = readFile(path);
        std::string error;
        const auto preset = dp::parsePreset(before, &error);
        if (!preset) {
            std::cerr << path << ": " << (before.empty() ? "cannot read" : error) << "\n";
            ++bad;
            continue;
        }
        const std::string after = dp::serialisePreset(*preset);
        if (after != before) {
            std::ofstream(path) << after;
            std::cout << "rewrote " << path << "\n";
        }
    }
    return bad == 0 ? 0 : 1;
}
} // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::string_view(argv[1]) == "--canon")
        return canon(argc, argv);
    std::string presetPath, outPath, sourceName = "mix";
    double seconds = 4.0, bpm = 172.0;
    int note = -1, os = 4;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const bool more = i + 1 < argc;
        if (arg == "--preset" && more)
            presetPath = argv[++i];
        else if (arg == "--out" && more)
            outPath = argv[++i];
        else if (arg == "--seconds" && more)
            seconds = std::clamp(std::atof(argv[++i]), 0.1, 120.0);
        else if (arg == "--bpm" && more)
            bpm = std::clamp(std::atof(argv[++i]), 30.0, 300.0);
        else if (arg == "--source" && more)
            sourceName = argv[++i];
        else if (arg == "--note" && more)
            note = std::clamp(std::atoi(argv[++i]), 0, 127);
        else if (arg == "--os" && more)
            os = std::atoi(argv[++i]);
        else {
            std::cerr << "unknown option: " << arg << "\n";
            return 2;
        }
    }
    dp::tools::Source source{};
    if (presetPath.empty() || outPath.empty() || !dp::tools::parseSource(sourceName, source)) {
        std::cerr << "usage: dp-render --preset P.json --out W.wav [--seconds 4] [--bpm 172] "
                     "[--source mix|bass|drums|noise] [--note N] [--os 4]\n";
        return 2;
    }
    const std::string text = readFile(presetPath);
    if (text.empty()) {
        std::cerr << "cannot open preset: " << presetPath << "\n";
        return 1;
    }
    std::string error;
    const auto preset = dp::parsePreset(text, &error);
    if (!preset) {
        std::cerr << "invalid preset: " << presetPath << ": " << error << "\n";
        return 1;
    }

    constexpr double kRate = 48000.0;
    constexpr int kBlock = 64;
    const int frames = static_cast<int>(seconds * kRate);
    auto audio = dp::tools::testSignal(source, frames, kRate, bpm);
    auto engine = std::make_unique<dp::Engine>();
    engine->prepare(kRate, kBlock, os);
    engine->setRoutes(preset->routes);
    engine->setModCurves(preset->curves);
    if (note >= 0)
        engine->noteOn(note);
    std::vector<float> l(kBlock), r(kBlock);
    for (int done = 0; done < frames; done += kBlock) {
        const int n = std::min(kBlock, frames - done);
        for (int i = 0; i < n; ++i) {
            l[static_cast<std::size_t>(i)] = audio[static_cast<std::size_t>(done + i) * 2u];
            r[static_cast<std::size_t>(i)] = audio[static_cast<std::size_t>(done + i) * 2u + 1u];
        }
        const dp::Transport t{bpm, static_cast<double>(done) / kRate * bpm / 60.0, true};
        engine->process(preset->params, t, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            audio[static_cast<std::size_t>(done + i) * 2u] = l[static_cast<std::size_t>(i)];
            audio[static_cast<std::size_t>(done + i) * 2u + 1u] = r[static_cast<std::size_t>(i)];
        }
    }
    if (!hba::core::writeWavFloat(outPath, audio, 2, static_cast<int>(kRate))) {
        std::cerr << "failed to write " << outPath << "\n";
        return 1;
    }
    return 0;
}
