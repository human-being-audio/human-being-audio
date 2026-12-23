// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline renderer for Torus Glide presets -> 48 kHz float WAV, for listening, the macro audit
// (.claude/skills/hba-preset-macros) and quantitative checks.
//
//   tg-render --preset P.json --out W.wav [--bars 4] [--bpm 172] [--note N] [--os 4] [--velocity 0.95]
//       A fixed length from the loop's start, the note (default: C2 + the preset's Root Key) held throughout, the
//       transport playing from bar 1, the level exactly as the engine plays it (macro1..8 read from the preset).
//   tg-render P.json W.wav [seconds=3] [bpm=172] [note=41]
//       The showcase form: a 0.35 s pre-roll, then peak-normalised to -3 dBFS with a 15 ms fade.
#include "tg/engine.h"
#include "tg/export.h"
#include "tg/preset.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::optional<tg::PresetData> loadPreset(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "cannot open preset: " << path << "\n";
        return std::nullopt;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string error;
    auto preset = tg::parsePresetJson(ss.str(), &error);
    if (!preset)
        std::cerr << "invalid preset: " << path << ": " << error << "\n";
    return preset;
}

std::unique_ptr<tg::Engine> makeEngine(const tg::PresetData& preset, int os) {
    auto engine = std::make_unique<tg::Engine>();
    engine->prepare(48000.0, 64, os);
    engine->setModCurves(preset.curves);
    engine->setRoutes(preset.routes);
    engine->setSceneMatrix(preset.matrix);
    return engine;
}

int renderRaw(int argc, char** argv) {
    std::string presetPath, outPath;
    int bars = 4, note = -1, os = 4;
    double bpm = 172.0;
    float velocity = tg::kShownVelocity;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const bool more = i + 1 < argc;
        if (arg == "--preset" && more)
            presetPath = argv[++i];
        else if (arg == "--out" && more)
            outPath = argv[++i];
        else if (arg == "--bars" && more)
            bars = std::clamp(std::atoi(argv[++i]), 1, 32);
        else if (arg == "--bpm" && more)
            bpm = std::clamp(std::atof(argv[++i]), tg::kMinBpm, tg::kMaxBpm);
        else if (arg == "--note" && more)
            note = std::clamp(std::atoi(argv[++i]), 12, 108);
        else if (arg == "--os" && more)
            os = std::atoi(argv[++i]);
        else if (arg == "--velocity" && more)
            velocity = std::clamp(static_cast<float>(std::atof(argv[++i])), 0.05f, 1.0f);
        else {
            std::cerr << "unknown option: " << arg << "\n";
            return 2;
        }
    }
    if (presetPath.empty() || outPath.empty()) {
        std::cerr << "usage: tg-render --preset P.json --out W.wav [--bars 4] [--bpm 172] [--note N] [--os 4]\n";
        return 2;
    }
    const auto preset = loadPreset(presetPath);
    if (!preset)
        return 1;
    tg::Params params = preset->params;
    params[tg::ParamId::padTouch] = 0.0f;
    params[tg::ParamId::padHold] = 0.0f;
    params[tg::ParamId::bypass] = 0.0f;
    if (note < 0)
        note = 36 + params.choice(tg::ParamId::rootKey);

    constexpr double sr = 48000.0;
    constexpr int kBlock = 64;
    const int total = static_cast<int>(std::llround(bars * 4.0 * 60.0 / bpm * sr));
    auto engine = makeEngine(*preset, os);
    engine->noteOn(note, velocity);
    std::vector<float> stereo(static_cast<std::size_t>(total) * 2u, 0.0f);
    std::vector<float> l(kBlock), r(kBlock);
    for (int done = 0; done < total;) {
        const int n = std::min(kBlock, total - done);
        const tg::Transport t{bpm, static_cast<double>(done) / sr * bpm / 60.0, true};
        engine->process(params, t, l.data(), r.data(), n, nullptr);
        for (int i = 0; i < n; ++i) {
            stereo[static_cast<std::size_t>(done + i) * 2u] = l[static_cast<std::size_t>(i)];
            stereo[static_cast<std::size_t>(done + i) * 2u + 1u] = r[static_cast<std::size_t>(i)];
        }
        done += n;
    }
    if (!tg::writeWavFloat(outPath, stereo, static_cast<int>(sr))) {
        std::cerr << "failed to write " << outPath << "\n";
        return 1;
    }
    return 0;
}

int renderShowcase(int argc, char** argv) {
    const auto preset = loadPreset(argv[1]);
    if (!preset)
        return 1;
    const double seconds = argc > 3 ? std::atof(argv[3]) : 3.0;
    const double bpm = argc > 4 ? std::atof(argv[4]) : 172.0;
    const int note = argc > 5 ? std::atoi(argv[5]) : 41;
    constexpr double sr = 48000.0;
    constexpr int kBlock = 64;

    const int totalFrames = std::max(kBlock, static_cast<int>(std::llround(seconds * sr)));
    const int warmupFrames = static_cast<int>(std::llround(0.35 * sr));

    auto engine = makeEngine(*preset, 8);
    engine->noteOn(note, tg::kShownVelocity);

    std::vector<float> bufL(kBlock), bufR(kBlock);
    const double beatsPerSec = bpm / 60.0;
    int done = 0;
    while (done < warmupFrames) {
        const int n = std::min(kBlock, warmupFrames - done);
        tg::Transport t{bpm, -0.35 * beatsPerSec + (static_cast<double>(done) / sr) * beatsPerSec, true};
        engine->process(preset->params, t, bufL.data(), bufR.data(), n, nullptr);
        done += n;
    }

    std::vector<float> stereo(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    done = 0;
    float peak = 1e-6f;
    while (done < totalFrames) {
        const int n = std::min(kBlock, totalFrames - done);
        tg::Transport t{bpm, (static_cast<double>(done) / sr) * beatsPerSec, true};
        engine->process(preset->params, t, bufL.data(), bufR.data(), n, nullptr);
        for (int i = 0; i < n; ++i) {
            const float l = bufL[static_cast<std::size_t>(i)];
            const float r = bufR[static_cast<std::size_t>(i)];
            stereo[static_cast<std::size_t>(done + i) * 2u] = l;
            stereo[static_cast<std::size_t>(done + i) * 2u + 1u] = r;
            peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
        }
        done += n;
    }

    // Peak-calibrate to -3.0 dBFS with a 15 ms tail fade-out
    const float gain = 0.70794578f / peak;
    const int fadeFrames = static_cast<int>(std::llround(0.015 * sr));
    for (int i = 0; i < totalFrames; ++i) {
        float env = 1.0f;
        if (i >= totalFrames - fadeFrames)
            env = static_cast<float>(totalFrames - 1 - i) / static_cast<float>(fadeFrames);
        stereo[static_cast<std::size_t>(i) * 2u] *= gain * env;
        stereo[static_cast<std::size_t>(i) * 2u + 1u] *= gain * env;
    }

    if (!tg::writeWavFloat(argv[2], stereo, static_cast<int>(sr))) {
        std::cerr << "failed to write wav\n";
        return 1;
    }
    std::cout << "Rendered " << seconds << "s -> " << argv[2] << "\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::string_view(argv[1]).rfind("--", 0) == 0)
        return renderRaw(argc, argv);
    if (argc < 3) {
        std::cerr << "usage: tg-render --preset P.json --out W.wav [--bars 4] [--bpm 172] [--note N] [--os 4]\n"
                     "       tg-render <preset.json> <out.wav> [seconds=3.0] [bpm=172] [note=41]\n";
        return 1;
    }
    return renderShowcase(argc, argv);
}
