// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI audio renderer for Tract Form (macro_audit.py, ear-checks, showcase clips, and benchmarks).
#include "offline.h"

#include <hba/core/wav.h>

#include <cmath>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    std::string presetPath;
    std::string outPath = "out.wav";
    tf::offline::Setup setup;
    bool audition = false;
    bool phraseGiven = false, bpmGiven = false, secondsGiven = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&]() -> std::string { return (i + 1 < argc) ? argv[++i] : ""; };
        if (arg == "--preset")
            presetPath = next();
        else if (arg == "--out")
            outPath = next();
        else if (arg == "--phrase") {
            setup.phrase = next();
            phraseGiven = true;
        } else if (arg == "--sr")
            setup.sampleRate = std::stod(next());
        else if (arg == "--bpm") {
            setup.bpm = std::stod(next());
            bpmGiven = true;
        } else if (arg == "--seconds") {
            setup.seconds = std::stod(next());
            secondsGiven = true;
        } else if (arg == "--os")
            setup.oversampling = std::stoi(next());
        else if (arg == "--wheel")
            setup.wheel = std::stof(next());
        else if (arg == "--audition")
            audition = true;
        else if (arg == "--dry")
            setup.dry = true;
        else if (outPath == "out.wav" && !arg.empty() && arg[0] != '-')
            outPath = arg;
        else {
            std::cerr << "Unknown argument: " << arg << "\n";
            return 1;
        }
    }

    tf::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream ifs(presetPath);
        if (!ifs) {
            std::cerr << "Could not open preset: " << presetPath << "\n";
            return 1;
        }
        std::ostringstream ss;
        ss << ifs.rdbuf();
        std::string err;
        auto parsed = tf::parsePreset(ss.str(), &err);
        if (!parsed) {
            std::cerr << "Preset parse error: " << err << "\n";
            return 1;
        }
        preset = std::move(*parsed);
    }
    if (audition) {
        const auto played = tf::offline::audition(preset);
        setup.phrase = phraseGiven ? setup.phrase : played.phrase;
        setup.bpm = bpmGiven ? setup.bpm : played.bpm;
        setup.seconds = secondsGiven ? setup.seconds : played.seconds;
    }

    const double sr = setup.sampleRate;
    if (!(sr >= 8000 && sr <= 384000 && setup.bpm > 0 && setup.seconds > 0 && setup.seconds <= 600)) {
        std::cerr << "Check the sample rate, tempo and duration.\n";
        return 1;
    }
    if (tf::offline::phrase(setup.phrase, sr, setup.bpm, setup.seconds).empty()) {
        std::cerr << "Choose bass, held, four-bars, lead, chord, keys or pluck and allow time for a note.\n";
        return 1;
    }

    const auto take = tf::offline::render(preset, setup);
    std::vector<float> interleaved(take.left.size() * 2u, 0.0f);
    for (std::size_t i = 0; i < take.left.size(); ++i) {
        interleaved[i * 2u] = take.left[i];
        interleaved[i * 2u + 1u] = take.right[i];
    }
    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(std::lround(sr)))) {
        std::cerr << "Failed to write WAV: " << outPath << "\n";
        return 1;
    }
    return 0;
}
