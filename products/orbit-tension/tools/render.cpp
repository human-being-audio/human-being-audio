// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline renderer for Orbit Tension presets -> 48 kHz float WAV, for listening, macro audits, and
// preset canonicalisation (--canon).
#include "co/engine.h"
#include "co/preset.h"
#include "test_signal.h"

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
                                              co::parsePreset, co::serialisePreset, co::kParams);

    std::string presetPath, outPath, inPath, sourceName = "mix";
    double seconds = 4.0, bpm = 172.0;
    int note = -1;
    bool morphSweep = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const bool more = i + 1 < argc;
        if (arg == "--preset" && more)
            presetPath = argv[++i];
        else if (arg == "--out" && more)
            outPath = argv[++i];
        else if (arg == "--in" && more)
            inPath = argv[++i];
        else if (arg == "--seconds" && more)
            seconds = std::clamp(std::atof(argv[++i]), 0.1, 120.0);
        else if (arg == "--bpm" && more)
            bpm = std::clamp(std::atof(argv[++i]), co::kMinBpm, co::kMaxBpm);
        else if (arg == "--source" && more)
            sourceName = argv[++i];
        else if (arg == "--note" && more)
            note = std::clamp(std::atoi(argv[++i]), 0, 127);
        else if (arg == "--morph-sweep")
            morphSweep = true;
        else {
            std::cerr << "unknown option: " << arg << "\n";
            return 2;
        }
    }

    co::tools::Source source{};
    if (presetPath.empty() || outPath.empty() || (inPath.empty() && !co::tools::parseSource(sourceName, source))) {
        std::cerr << "usage: co-render --preset P.json --out W.wav [--in IN.wav] [--seconds 4] [--bpm 172] "
                     "[--source mix|bass|drums|synth|stab|impulse] [--note N] [--morph-sweep]\n";
        return 2;
    }

    const std::string text = hba::core::readPresetText(presetPath);
    if (text.empty()) {
        std::cerr << "cannot open preset: " << presetPath << "\n";
        return 1;
    }
    std::string error;
    const auto preset = co::parsePreset(text, &error);
    if (!preset) {
        std::cerr << "invalid preset: " << presetPath << ": " << error << "\n";
        return 1;
    }

    double rate = 48000.0;
    constexpr int kBlock = 64;
    std::vector<float> audio;
    int frames = 0;
    if (!inPath.empty()) {
        const auto wav = hba::core::readWav(inPath);
        if (!wav || wav->channels <= 0 || wav->interleaved.empty()) {
            std::cerr << "cannot read input wav: " << inPath << "\n";
            return 1;
        }
        rate = static_cast<double>(wav->sampleRate);
        frames = static_cast<int>(wav->interleaved.size() / static_cast<std::size_t>(wav->channels));
        audio.resize(static_cast<std::size_t>(frames) * 2u);
        for (int i = 0; i < frames; ++i) {
            const float l0 = wav->interleaved[static_cast<std::size_t>(i * wav->channels)];
            const float r0 = wav->channels > 1 ? wav->interleaved[static_cast<std::size_t>(i * wav->channels + 1)] : l0;
            audio[static_cast<std::size_t>(i) * 2u] = l0;
            audio[static_cast<std::size_t>(i) * 2u + 1u] = r0;
        }
    } else {
        frames = static_cast<int>(seconds * rate);
        audio = co::tools::testSignal(source, frames, rate, bpm);
    }
    auto engine = std::make_unique<co::Engine>();
    engine->prepare(rate, kBlock);
    engine->setRoutes(preset->routes);
    engine->setModCurves(preset->curves);
    if (note >= 0)
        engine->noteOn(note);

    co::Params liveParams = preset->params;
    std::vector<float> l(kBlock), r(kBlock);
    for (int done = 0; done < frames; done += kBlock) {
        const int n = std::min(kBlock, frames - done);
        if (morphSweep) {
            const float u = static_cast<float>(done) / static_cast<float>(std::max(frames, 1));
            liveParams.set(co::ParamId::morph, 0.5f - 0.5f * std::cos(2.0f * 3.14159265f * u));
        }
        for (int i = 0; i < n; ++i) {
            l[static_cast<std::size_t>(i)] = audio[static_cast<std::size_t>(done + i) * 2u];
            r[static_cast<std::size_t>(i)] = audio[static_cast<std::size_t>(done + i) * 2u + 1u];
        }
        const co::Transport t{bpm, static_cast<double>(done) / rate * bpm / 60.0, true};
        engine->process(liveParams, t, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            audio[static_cast<std::size_t>(done + i) * 2u] = l[static_cast<std::size_t>(i)];
            audio[static_cast<std::size_t>(done + i) * 2u + 1u] = r[static_cast<std::size_t>(i)];
        }
    }

    if (!hba::core::writeWavFloat(outPath, audio, 2, static_cast<int>(rate))) {
        std::cerr << "failed to write " << outPath << "\n";
        return 1;
    }
    return 0;
}
