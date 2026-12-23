// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Plays a preset without a plug-in, for looking at what it does and for quantitative checks.
//
//   st-render --preset P.json --out W.csv [--seconds 4] [--bpm 172] [--source mix|bass|drums|noise] [--note N]
//             [--in mono-or-stereo.wav]
//       One row each 60th of a second: the time, the scene's eight controls as played, then what the ear heard. The
//       preset plays over the built-in test material (hba/core/test_signals.h) or a WAV, the transport rolling from
//       bar 1. --note holds a MIDI note throughout.
//   st-render --canon P.json [Q.json ...]
//       Rewrites each preset as Stage itself writes it (every parameter, in order, values as they read back), so a
//       preset edited by hand or by a script is checked and put in the form the tests hold the bank to.
#include "st/engine.h"
#include "st/preset.h"

#include <hba/core/preset_canon.h>
#include <hba/core/test_signals.h>
#include <hba/core/wav.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

int main(int argc, char** argv) {
    if (argc >= 3 && std::string_view(argv[1]) == "--canon")
        return hba::core::canonicalisePresets(std::span(argv, static_cast<std::size_t>(argc)).subspan(2),
                                              st::parsePreset, st::serialisePreset, st::kParams);
    std::string presetPath, outPath, inputPath, sourceName = "mix";
    double seconds = 4.0, bpm = 172.0;
    int note = -1;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const bool more = i + 1 < argc;
        if (arg == "--preset" && more)
            presetPath = argv[++i];
        else if (arg == "--out" && more)
            outPath = argv[++i];
        else if (arg == "--in" && more)
            inputPath = argv[++i];
        else if (arg == "--seconds" && more)
            seconds = std::clamp(std::atof(argv[++i]), 0.1, 600.0);
        else if (arg == "--bpm" && more)
            bpm = std::clamp(std::atof(argv[++i]), 30.0, 300.0);
        else if (arg == "--source" && more)
            sourceName = argv[++i];
        else if (arg == "--note" && more)
            note = std::clamp(std::atoi(argv[++i]), 0, 127);
        else {
            std::cerr << "unknown option: " << arg << "\n";
            return 2;
        }
    }
    hba::core::TestSource source{};
    if (presetPath.empty() || outPath.empty() || !hba::core::parseTestSource(sourceName, source)) {
        std::cerr << "usage: st-render --preset P.json --out W.csv [--seconds 4] [--bpm 172] "
                     "[--source mix|bass|drums|noise] [--note N] [--in mono-or-stereo.wav]\n";
        return 2;
    }
    std::string error;
    const auto preset = st::parsePreset(hba::core::readPresetText(presetPath), &error);
    if (!preset) {
        std::cerr << "invalid preset: " << presetPath << ": " << error << "\n";
        return 1;
    }
    int rate = 48000;
    std::vector<float> audio;
    if (inputPath.empty()) {
        audio = hba::core::testSignal(source, static_cast<int>(seconds * rate), rate, bpm);
    } else {
        const auto wav = hba::core::readWav(inputPath);
        if (!wav || wav->channels < 1 || wav->channels > 2 || wav->interleaved.empty()) {
            std::cerr << "expected a mono or stereo WAV: " << inputPath << "\n";
            return 1;
        }
        rate = wav->sampleRate;
        for (std::size_t i = 0; i < wav->interleaved.size(); i += static_cast<std::size_t>(wav->channels)) {
            audio.push_back(wav->interleaved[i]);
            audio.push_back(wav->interleaved[i + static_cast<std::size_t>(wav->channels - 1)]);
        }
    }
    std::ofstream out(outPath);
    out << "seconds";
    for (int k = 1; k <= st::kKnobCount; ++k)
        out << ",knob" << k;
    out << ",level,low,mid,high,onset,bright,noise,pitch\n";

    auto engine = std::make_unique<st::Engine>();
    engine->prepare(rate);
    engine->setRoutes(preset->routes);
    engine->setModCurves(preset->curves);
    if (note >= 0)
        engine->noteOn(note, 0.8f);
    const int block = rate / 60;
    std::vector<float> l(static_cast<std::size_t>(block)), r(l.size());
    const int frames = static_cast<int>(audio.size() / 2);
    for (int done = 0; done + block <= frames; done += block) {
        for (std::size_t i = 0; i < l.size(); ++i) {
            l[i] = audio[(static_cast<std::size_t>(done) + i) * 2];
            r[i] = audio[(static_cast<std::size_t>(done) + i) * 2 + 1];
        }
        const double at = static_cast<double>(done) / rate;
        engine->process(preset->params, {bpm, at * bpm / 60.0, true}, l.data(), r.data(), block);
        const auto& t = engine->telemetry();
        out << at;
        for (int k = 0; k < st::kKnobCount; ++k)
            out << ',' << t.played[static_cast<std::size_t>(st::knobParam(k))];
        const auto& h = t.heard;
        out << ',' << h.level << ',' << h.low << ',' << h.mid << ',' << h.high << ',' << h.onset << ',' << h.bright
            << ',' << h.noise << ',' << h.pitch << '\n';
    }
    return out ? 0 : 1;
}
