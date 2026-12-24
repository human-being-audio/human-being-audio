// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI renderer for Hitglide presets, macro_audit.py, and ear-check WAV generation.
#include "rc/engine.h"
#include "rc/preset.h"
#include "test_signal.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

int main(int argc, char** argv) {
    std::string presetPath;
    std::string outPath;
    std::string phrase = "break";
    double bpm = 0.0;
    double sr = 48000.0;
    double bars = 2.0;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--preset" && i + 1 < argc)
            presetPath = argv[++i];
        else if (arg == "--out" && i + 1 < argc)
            outPath = argv[++i];
        else if (arg == "--phrase" && i + 1 < argc)
            phrase = argv[++i];
        else if (arg == "--bpm" && i + 1 < argc)
            bpm = std::strtod(argv[++i], nullptr);
        else if (arg == "--sr" && i + 1 < argc)
            sr = std::strtod(argv[++i], nullptr);
        else if (arg == "--bars" && i + 1 < argc)
            bars = std::strtod(argv[++i], nullptr);
        else if (outPath.empty() && !arg.starts_with('-'))
            outPath = arg;
        else { // an option it does not know, never a file of that name
            outPath.clear();
            break;
        }
    }

    if (outPath.empty()) {
        std::fprintf(stderr, "usage: rc-render --out FILE [--preset FILE] [--phrase break|house|phonk|dream|silent] "
                             "[--bpm N] [--bars N] [--sr N]\n");
        return 2;
    }

    rc::Preset preset;
    if (!presetPath.empty()) {
        std::string err;
        auto parsed = rc::parsePreset(readFile(presetPath), &err);
        if (!parsed) {
            std::fprintf(stderr, "rc-render: failed to parse '%s': %s\n", presetPath.c_str(), err.c_str());
            return 1;
        }
        preset = std::move(*parsed);
    }

    if (bpm <= 10.0)
        bpm = static_cast<double>(preset.params[rc::ParamId::internalBpm]);
    bpm = std::clamp(bpm, 60.0, 220.0);

    // Pre-roll 1 bar so rolling capture ring has a real live transient captured before bar 1.
    const double beatsPerSec = bpm / 60.0;
    const double framesPerBeat = sr / beatsPerSec;
    const int preRollFrames = static_cast<int>(std::llround(4.0 * framesPerBeat));
    const int renderFrames = static_cast<int>(std::llround(bars * 4.0 * framesPerBeat));
    const int totalFrames = preRollFrames + renderFrames;

    std::vector<float> left;
    std::vector<float> right;
    rc::tools::renderTestStimulus(phrase, bpm, sr, totalFrames, left, right);

    rc::Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(preset.routes);
    engine.setModCurves(preset.curves);

    const auto trigMode = static_cast<rc::TriggerMode>(preset.params.choice(rc::ParamId::trigger));
    const int midiBaseNote = static_cast<int>(std::lround(preset.params[rc::ParamId::targetNote]));

    constexpr int kBlock = 64;
    bool midiDown = false;
    for (int pos = 0; pos < totalFrames; pos += kBlock) {
        const int n = std::min(kBlock, totalFrames - pos);
        const double ppq = static_cast<double>(pos) / framesPerBeat;
        const double clipBeats = static_cast<double>(pos - preRollFrames) / framesPerBeat;

        rc::Params p = preset.params;
        // Exercise Perform & MIDI presets cleanly on beats 2..4 and 6..8 so every macro audit hears live fusion!
        const bool cueWindow = (clipBeats >= 2.0 && clipBeats < 3.95) || (clipBeats >= 6.0 && clipBeats < 7.95);
        if (trigMode == rc::TriggerMode::perform) {
            p[rc::ParamId::fire] = cueWindow ? 1.0f : 0.0f;
        } else if (trigMode == rc::TriggerMode::midi) {
            if (cueWindow && !midiDown) {
                const int note = (clipBeats >= 5.0) ? std::min(84, midiBaseNote + 3) : midiBaseNote;
                engine.noteOn(note);
                midiDown = true;
            } else if (!cueWindow && midiDown) {
                engine.allNotesOff();
                midiDown = false;
            }
        }

        const rc::Transport tr{bpm, ppq, true};
        engine.process(p, tr, left.data() + pos, right.data() + pos, n);
    }

    std::vector<float> stereo(static_cast<std::size_t>(renderFrames) * 2u, 0.0f);
    for (int i = 0; i < renderFrames; ++i) {
        stereo[static_cast<std::size_t>(i) * 2u] = left[static_cast<std::size_t>(preRollFrames + i)];
        stereo[static_cast<std::size_t>(i) * 2u + 1u] = right[static_cast<std::size_t>(preRollFrames + i)];
    }

    if (!hba::core::writeWavFloat(outPath, stereo, 2, static_cast<int>(std::llround(sr)))) {
        std::fprintf(stderr, "rc-render: failed to write '%s'\n", outPath.c_str());
        return 1;
    }
    return 0;
}
