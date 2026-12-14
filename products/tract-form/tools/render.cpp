// SPDX-License-Identifier: AGPL-3.0-or-later
// Offline CLI audio renderer for Tract Form (macro_audit.py, ear-checks, showcase clips, and benchmarks).
#include "tf/engine.h"
#include "tf/preset.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct NoteEvent {
    int sample = 0;
    bool on = true;
    int note = 60;
    float vel = 0.82f;
};

std::vector<NoteEvent> buildPhrase(const std::string& phrase, double sr, double bpm, double durationSec) {
    std::vector<NoteEvent> ev;
    const double beatSec = 60.0 / bpm;
    auto addNote = [&](double startBeat, double lenBeats, int note, float vel) {
        const int sOn = static_cast<int>(std::llround(startBeat * beatSec * sr));
        const int sOff = static_cast<int>(std::llround((startBeat + lenBeats) * beatSec * sr));
        const int maxS = static_cast<int>(std::llround(durationSec * sr)) - 64;
        if (sOn < maxS) {
            ev.push_back({sOn, true, note, vel});
            ev.push_back({std::min(sOff, maxS), false, note, 0.0f});
        }
    };

    if (phrase == "held") {
        addNote(0., 8., 41, .90f);
    } else if (phrase == "four-bars") {
        addNote(0., 16., 41, .90f);
    } else if (phrase == "chord") {
        // Lush Fm9 -> EbMaj9 progression showcasing polyphony, shimmer, and stereo space.
        for (int n : {53, 56, 60, 63, 67})
            addNote(0.0, 3.6, n, 0.78f);
        for (int n : {51, 55, 58, 62, 65})
            addNote(4.0, 3.6, n, 0.76f);
    } else if (phrase == "keys") {
        // Rhythmic electric-piano / chord-stab comping with velocity dynamics.
        for (int n : {53, 60, 63, 67})
            addNote(0.0, 1.4, n, 0.85f);
        for (int n : {55, 60, 63, 68})
            addNote(1.5, 1.2, n, 0.72f);
        for (int n : {51, 58, 62, 65})
            addNote(3.0, 2.0, n, 0.88f);
        for (int n : {48, 55, 60, 63})
            addNote(5.25, 2.2, n, 0.80f);
    } else if (phrase == "pluck") {
        // Expressive arpeggiated crystal pluck phrase.
        constexpr std::array<int, 12> notes{53, 60, 63, 67, 70, 67, 63, 60, 51, 58, 62, 65};
        for (std::size_t i = 0; i < notes.size(); ++i) {
            const float vel = (i % 4 == 0) ? 0.92f : ((i % 2 == 0) ? 0.76f : 0.64f);
            addNote(static_cast<double>(i) * 0.5, 0.38, notes[i], vel);
        }
    } else if (phrase == "lead") {
        // Expressive melodic lead line with overlapping legato notes.
        addNote(0.0, 1.1, 65, 0.88f);
        addNote(1.0, 0.6, 68, 0.82f);
        addNote(1.5, 1.1, 72, 0.90f);
        addNote(2.5, 1.6, 70, 0.85f);
        addNote(4.25, 1.2, 67, 0.84f);
        addNote(5.5, 2.0, 65, 0.86f);
    } else if (phrase == "bass") {
        // Rolling musical bassline spanning F1..C2.
        addNote(0.0, 1.75, 41, 0.90f);
        addNote(2.0, 0.85, 44, 0.84f);
        addNote(3.0, 0.90, 48, 0.88f);
        addNote(4.0, 1.75, 39, 0.92f);
        addNote(6.0, 1.60, 41, 0.86f);
    }

    std::stable_sort(ev.begin(), ev.end(), [](const NoteEvent& a, const NoteEvent& b) {
        if (a.sample != b.sample)
            return a.sample < b.sample;
        return !a.on && b.on;
    });
    return ev;
}

} // namespace

int main(int argc, char** argv) {
    std::string presetPath;
    std::string outPath = "out.wav";
    std::string phrase = "bass";
    double sr = 48000.0;
    double bpm = 128.0;
    double durationSec = 4.2;
    int osOverride = 0;
    float wheel = 0.0f;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&]() -> std::string { return (i + 1 < argc) ? argv[++i] : ""; };
        if (arg == "--preset")
            presetPath = next();
        else if (arg == "--out")
            outPath = next();
        else if (arg == "--phrase")
            phrase = next();
        else if (arg == "--sr")
            sr = std::stod(next());
        else if (arg == "--bpm")
            bpm = std::stod(next());
        else if (arg == "--seconds")
            durationSec = std::stod(next());
        else if (arg == "--os")
            osOverride = std::stoi(next());
        else if (arg == "--wheel")
            wheel = std::stof(next());
        else if (outPath == "out.wav" && !arg.empty() && arg[0] != '-')
            outPath = arg;
        else {
            std::cerr << "Unknown argument: " << arg << "\n";
            return 1;
        }
    }

    if (!(sr >= 8000 && sr <= 384000 && bpm > 0 && durationSec > 0 && durationSec <= 600)) {
        std::cerr << "Check the sample rate, tempo and duration.\n";
        return 1;
    }
    const auto events = buildPhrase(phrase, sr, bpm, durationSec);
    if (events.empty()) {
        std::cerr << "Choose bass, held, four-bars, lead, chord, keys or pluck and allow time for a note.\n";
        return 1;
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

    tf::Engine engine;
    engine.prepare(sr, 256);
    if (osOverride > 0)
        engine.setOversamplingOverride(osOverride);
    engine.setRoutes(preset.routes);
    engine.setModCurves(preset.curves);
    engine.setFseq(preset.sequence);
    engine.setVoicing(static_cast<tf::VoiceMode>(preset.params.choice(tf::ParamId::voiceMode)),
                      static_cast<tf::GlideMode>(preset.params.choice(tf::ParamId::glideMode)));

    const int totalSamples = std::max(256, static_cast<int>(std::llround(durationSec * sr)));
    std::vector<float> outL(static_cast<std::size_t>(totalSamples), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(totalSamples), 0.0f);

    std::size_t evIdx = 0;

    tf::Expression expr{};
    expr.modWheel = std::clamp(wheel, 0.0f, 1.0f);
    tf::Transport tr{};
    tr.bpm = bpm;
    tr.playing = true;
    engine.prepareInput(preset.params, tr);

    constexpr int kBlock = 128;
    int pos = 0;
    while (pos < totalSamples) {
        while (evIdx < events.size() && events[evIdx].sample <= pos) {
            if (events[evIdx].on)
                engine.noteOn(events[evIdx].note, events[evIdx].vel, 1);
            else
                engine.noteOff(events[evIdx].note, 1);
            ++evIdx;
        }

        int step = std::min(kBlock, totalSamples - pos);
        if (evIdx < events.size())
            step = std::min(step, events[evIdx].sample - pos);
        tr.ppq = (static_cast<double>(pos) / sr) * (bpm / 60.0);
        engine.process(preset.params, tr, expr, outL.data() + pos, outR.data() + pos, step);
        pos += step;
    }

    std::vector<float> interleaved(static_cast<std::size_t>(totalSamples) * 2u, 0.0f);
    for (int i = 0; i < totalSamples; ++i) {
        interleaved[static_cast<std::size_t>(i) * 2u] = outL[static_cast<std::size_t>(i)];
        interleaved[static_cast<std::size_t>(i) * 2u + 1u] = outR[static_cast<std::size_t>(i)];
    }
    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(std::lround(sr)))) {
        std::cerr << "Failed to write WAV: " << outPath << "\n";
        return 1;
    }
    return 0;
}
