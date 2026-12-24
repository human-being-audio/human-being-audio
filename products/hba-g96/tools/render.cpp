// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI renderer for HBAG96 presets, macro_audit.py, showcase demos, and ear spot-checks.
#include "ts/engine.h"
#include "ts/preset.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <array>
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

struct NoteEvent {
    double startBeat = 0.0;
    double endBeat = 1.0;
    int note = 60;
    float vel = 0.85f;
};

std::vector<NoteEvent> phraseNotes(const std::string& phrase) {
    if (phrase == "hold") {
        return {{0.0, 3.8, 60, 0.85f}};
    }
    if (phrase == "bass") {
        return {
            {0.0, 1.8, 41, 0.90f},
            {2.0, 3.6, 44, 0.85f},
            {4.0, 5.8, 39, 0.92f},
            {6.0, 7.6, 41, 0.88f},
        };
    }
    if (phrase == "arp") {
        const int notes[] = {48, 55, 60, 62, 67, 71, 67, 62, 53, 60, 65, 69, 72, 69, 65, 60};
        std::vector<NoteEvent> ev;
        for (int i = 0; i < 16; ++i)
            ev.push_back({0.5 * i, 0.5 * i + 0.42, notes[i], 0.80f + 0.12f * ((i % 4 == 0) ? 1.0f : 0.0f)});
        return ev;
    }
    if (phrase == "pad") {
        // Lush cinema / ambient Dm9 -> Bbmaj7 progression
        return {
            {0.0, 3.85, 50, 0.78f}, {0.0, 3.85, 57, 0.72f}, {0.0, 3.85, 60, 0.70f}, {0.0, 3.85, 64, 0.74f},
            {4.0, 7.85, 46, 0.80f}, {4.0, 7.85, 53, 0.72f}, {4.0, 7.85, 57, 0.72f}, {4.0, 7.85, 62, 0.76f},
        };
    }
    // Default "chord": rich expressive 2-bar musical progression (Fm9 -> Dbmaj7) exercising polyphony & sub lock
    return {
        {0.0, 3.7, 41, 0.84f}, {0.0, 3.7, 53, 0.76f}, {0.0, 3.7, 56, 0.74f},
        {0.0, 3.7, 60, 0.75f}, {0.0, 3.7, 63, 0.72f}, {4.0, 7.7, 49, 0.84f},
        {4.0, 7.7, 56, 0.76f}, {4.0, 7.7, 60, 0.75f}, {4.0, 7.7, 65, 0.78f},
    };
}

} // namespace

int main(int argc, char** argv) {
    std::string presetPath;
    std::string outPath;
    std::string phrase = "chord";
    double bpm = 120.0;
    double sr = 48000.0;
    double bars = 2.5;
    int sourceOverride = -1;
    std::vector<std::pair<std::string, float>> overrides;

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
        else if (arg == "--source" && i + 1 < argc)
            sourceOverride = std::atoi(argv[++i]);
        else if (arg == "--set" && i + 1 < argc) {
            const std::string kv = argv[++i];
            const auto eq = kv.find('=');
            if (eq != std::string::npos)
                overrides.emplace_back(kv.substr(0, eq), std::strtof(kv.substr(eq + 1).c_str(), nullptr));
        } else if (outPath.empty() && !arg.starts_with('-'))
            outPath = arg;
        else { // an option it does not know, never a file of that name
            outPath.clear();
            break;
        }
    }

    if (outPath.empty()) {
        std::fprintf(stderr, "usage: ts-render --out FILE [--preset FILE] [--phrase chord|pad|arp|bass|hold] "
                             "[--bpm N] [--bars N] [--sr N] [--source 0..5] [--set key=val]\n");
        return 2;
    }

    ts::Preset preset;
    if (!presetPath.empty()) {
        std::string err;
        auto parsed = ts::parsePreset(readFile(presetPath), &err);
        if (!parsed) {
            std::fprintf(stderr, "ts-render: failed to parse '%s': %s\n", presetPath.c_str(), err.c_str());
            return 1;
        }
        preset = std::move(*parsed);
    }
    if (sourceOverride >= 0 && sourceOverride < ts::kBuiltInSourceCount)
        preset.params[ts::ParamId::source] = static_cast<float>(sourceOverride);
    for (const auto& [k, v] : overrides) {
        if (auto id = ts::findParam(k))
            preset.params[*id] = ts::clampValue(ts::spec(*id), v);
    }

    bpm = std::clamp(bpm, ts::kMinBpm, ts::kMaxBpm);
    const double framesPerBeat = sr / (bpm / 60.0);
    const int totalFrames = static_cast<int>(std::llround(bars * 4.0 * framesPerBeat));

    ts::Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(preset.routes);
    engine.setModCurves(preset.curves);

    auto events = phraseNotes(phrase);
    // Repeat events cleanly if bars > 2
    const auto baseCount = events.size();
    for (int rep = 1; rep * 8.0 < bars * 4.0 - 2.0; ++rep) {
        for (std::size_t i = 0; i < baseCount; ++i) {
            auto e = events[i];
            e.startBeat += 8.0 * rep;
            e.endBeat += 8.0 * rep;
            events.push_back(e);
        }
    }

    std::vector<bool> started(events.size(), false);
    std::vector<bool> ended(events.size(), false);
    std::vector<float> outL(static_cast<std::size_t>(totalFrames), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(totalFrames), 0.0f);

    constexpr int kBlock = 64;
    const ts::Expression expr{};
    for (int pos = 0; pos < totalFrames; pos += kBlock) {
        const int n = std::min(kBlock, totalFrames - pos);
        const double beat = static_cast<double>(pos) / framesPerBeat;
        for (std::size_t i = 0; i < events.size(); ++i) {
            if (!started[i] && beat >= events[i].startBeat) {
                engine.noteOn(events[i].note, events[i].vel);
                started[i] = true;
            }
            if (!ended[i] && beat >= events[i].endBeat) {
                engine.noteOff(events[i].note);
                ended[i] = true;
            }
        }
        const ts::Transport tr{bpm, beat, true};
        engine.process(preset.params, tr, expr, outL.data() + pos, outR.data() + pos, n);
    }

    std::vector<float> stereo(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    for (int i = 0; i < totalFrames; ++i) {
        stereo[static_cast<std::size_t>(i) * 2u] = outL[static_cast<std::size_t>(i)];
        stereo[static_cast<std::size_t>(i) * 2u + 1u] = outR[static_cast<std::size_t>(i)];
    }
    if (!hba::core::writeWavFloat(outPath, stereo, 2, static_cast<int>(std::llround(sr)))) {
        std::fprintf(stderr, "ts-render: failed to write '%s'\n", outPath.c_str());
        return 1;
    }
    return 0;
}
