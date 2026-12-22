// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline renderer for Drive Braid presets -> 48 kHz float WAV, for listening and quantitative checks.
//
//   xd-render --preset P.json --out W.wav [--seconds 4] [--bpm 172] [--source mix|bass|drums|noise] [--note N]
//             [--os 4] [--in mono-or-stereo.wav] [--dry-out dry.wav]
//       --in uses the full input at its own rate. --dry-out writes the unprocessed source.
//       The preset (macro1..8 read from it) played over the built-in test material (hba/core/test_signals.h), the
//       transport playing from bar 1, the level exactly as the engine plays it. --note holds a MIDI note
//       throughout (for presets that track the played note).
//   xd-render --canon P.json [Q.json ...]
//       Rewrites each preset as Drive Braid itself writes it (every parameter, in order, values as they read back), so
//       a preset edited by hand or by a script is checked and put in the form the tests hold the bank to.
#include "xd/engine.h"
#include "xd/preset.h"
#include <hba/core/test_signals.h>

#include <hba/core/preset_canon.h>
#include <hba/core/wav.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

int main(int argc, char** argv) {
    if (argc >= 3 && std::string_view(argv[1]) == "--canon")
        return hba::core::canonicalisePresets(std::span(argv, static_cast<std::size_t>(argc)).subspan(2),
                                              xd::parsePreset, xd::serialisePreset, xd::kParams);
    std::string presetPath, outPath, inputPath, dryPath, sourceName = "mix";
    double seconds = 4.0, bpm = 172.0;
    int note = -1, os = 4;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const bool more = i + 1 < argc;
        if (arg == "--preset" && more)
            presetPath = argv[++i];
        else if (arg == "--out" && more)
            outPath = argv[++i];
        else if (arg == "--in" && more)
            inputPath = argv[++i];
        else if (arg == "--dry-out" && more)
            dryPath = argv[++i];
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
    hba::core::TestSource source{};
    if (presetPath.empty() || outPath.empty() || (os != 2 && os != 4 && os != 8) ||
        !hba::core::parseTestSource(sourceName, source)) {
        std::cerr
            << "usage: xd-render --preset P.json --out W.wav [--seconds 4] [--bpm 172] "
               "[--source mix|bass|drums|noise] [--note N] [--os 4] [--in mono-or-stereo.wav] [--dry-out dry.wav]\n";
        return 2;
    }
    const std::string text = hba::core::readPresetText(presetPath);
    if (text.empty()) {
        std::cerr << "cannot open preset: " << presetPath << "\n";
        return 1;
    }
    std::string error;
    const auto preset = xd::parsePreset(text, &error);
    if (!preset) {
        std::cerr << "invalid preset: " << presetPath << ": " << error << "\n";
        return 1;
    }

    constexpr int kBlock = 64;
    int rate = 48000;
    std::vector<float> audio;
    if (inputPath.empty()) {
        audio = hba::core::testSignal(source, static_cast<int>(seconds * rate), rate, bpm);
    } else {
        auto wav = hba::core::readWav(inputPath);
        if (!wav || wav->sampleRate < 22050 || wav->channels > 2 || wav->interleaved.empty()) {
            std::cerr << "expected mono or stereo PCM16/24 or float WAV, at least 22050 Hz: " << inputPath << "\n";
            return 1;
        }
        rate = wav->sampleRate;
        if (wav->channels == 2)
            audio = std::move(wav->interleaved);
        else {
            audio.reserve(wav->interleaved.size() * 2);
            for (const float x : wav->interleaved) {
                audio.push_back(x);
                audio.push_back(x);
            }
        }
    }
    if (!dryPath.empty() && !hba::core::writeWavFloat(dryPath, audio, 2, rate)) {
        std::cerr << "failed to write " << dryPath << "\n";
        return 1;
    }
    const int frames = static_cast<int>(audio.size() / 2);
    auto engine = std::make_unique<xd::Engine>();
    engine->prepare(rate, kBlock, os);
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
        const xd::Transport t{bpm, static_cast<double>(done) / rate * bpm / 60.0, true};
        engine->process(preset->params, t, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            audio[static_cast<std::size_t>(done + i) * 2u] = l[static_cast<std::size_t>(i)];
            audio[static_cast<std::size_t>(done + i) * 2u + 1u] = r[static_cast<std::size_t>(i)];
        }
    }
    if (!hba::core::writeWavFloat(outPath, audio, 2, rate)) {
        std::cerr << "failed to write " << outPath << "\n";
        return 1;
    }
    return 0;
}
