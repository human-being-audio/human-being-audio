// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Headless Cutline renderer: exports a preset's 960-PPQ .mid groove/slice (--mid) and/or its audition kit as a
// stereo 48 kHz 32-bit float WAV (--wav), like every other product renderer. Optional --chord "48,55,58,62" holds
// a chord for the MIDI Slicer.
#include "cl/preset.h"
#include "cl/render.h"
#include "cl/smf.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    std::string presetPath;
    std::string midiOut;
    std::string wavOut;
    std::string chordArg;
    double bpm = 172.0;
    double seconds = 5.6;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--preset") == 0 && i + 1 < argc)
            presetPath = argv[++i];
        else if (std::strcmp(argv[i], "--mid") == 0 && i + 1 < argc)
            midiOut = argv[++i];
        else if (std::strcmp(argv[i], "--wav") == 0 && i + 1 < argc)
            wavOut = argv[++i];
        else if (std::strcmp(argv[i], "--chord") == 0 && i + 1 < argc)
            chordArg = argv[++i];
        else if (std::strcmp(argv[i], "--bpm") == 0 && i + 1 < argc)
            bpm = std::atof(argv[++i]);
        else if (std::strcmp(argv[i], "--seconds") == 0 && i + 1 < argc)
            seconds = std::atof(argv[++i]);
    }

    cl::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream in(presetPath);
        if (!in) {
            std::fprintf(stderr, "Failed to open preset: %s\n", presetPath.c_str());
            return 1;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        std::string err;
        auto parsed = cl::parsePreset(ss.str(), &err);
        if (!parsed) {
            std::fprintf(stderr, "Preset parse error: %s\n", err.c_str());
            return 1;
        }
        preset = std::move(*parsed);
    }

    cl::HeldNotes held;
    if (!chordArg.empty()) {
        std::stringstream ss(chordArg);
        std::string item;
        while (std::getline(ss, item, ',')) {
            if (!item.empty())
                held.push(std::atoi(item.c_str()), 108);
        }
    }

    if (!midiOut.empty()) {
        const auto bytes = cl::exportSmf(preset.params, preset.routes, preset.curves, held, bpm,
                                         preset.params.choice(cl::ParamId::scene), preset.bank);
        std::ofstream out(midiOut, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!out) {
            std::fprintf(stderr, "Failed to write MIDI file: %s\n", midiOut.c_str());
            return 1;
        }
        std::printf("Wrote %zu bytes to %s\n", bytes.size(), midiOut.c_str());
    }

    if (!wavOut.empty()) {
        cl::RenderRequest request;
        request.params = preset.params;
        request.routes = preset.routes;
        request.curves = preset.curves;
        request.bank = preset.bank;
        request.held = held;
        request.bpm = bpm;
        const std::vector<float> interleaved = cl::renderAudio(request, seconds * bpm / 60.0);
        if (!hba::core::writeWavFloat(wavOut, interleaved, 2, static_cast<int>(request.sampleRate))) {
            std::fprintf(stderr, "Failed to write WAV file: %s\n", wavOut.c_str());
            return 1;
        }
        std::printf("Wrote %zu stereo frames to %s\n", interleaved.size() / 2u, wavOut.c_str());
    }

    return 0;
}
