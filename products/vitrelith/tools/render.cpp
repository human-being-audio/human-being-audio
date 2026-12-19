// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI audio renderer for Vitrelith (macro_audit.py, ear-checks, showcase clips, and benchmarks).
#include "vt/engine.h"
#include "vt/preset.h"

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

    if (phrase == "chord" || phrase == "pad") {
        // Lush Fm9 -> EbMaj9 progression highlighting modal shimmer, formant choir, and chamber bloom.
        for (int n : {53, 56, 60, 63, 67})
            addNote(0.0, 3.6, n, 0.78f);
        for (int n : {51, 55, 58, 62, 65})
            addNote(4.0, 3.6, n, 0.76f);
    } else if (phrase == "keys" || phrase == "ukg") {
        // Syncopated 2-step / modern dance chord comping with expressive velocity layers.
        for (int n : {53, 56, 60, 63})
            addNote(0.0, 0.9, n, 0.88f);
        for (int n : {53, 56, 60, 63})
            addNote(1.5, 0.65, n, 0.66f);
        for (int n : {55, 58, 62, 65})
            addNote(2.75, 1.1, n, 0.92f);
        for (int n : {51, 55, 58, 62})
            addNote(4.5, 1.4, n, 0.82f);
        for (int n : {48, 55, 60, 63})
            addNote(6.25, 1.3, n, 0.86f);
    } else if (phrase == "techno") {
        // Hypnotic 16th-note syncopated Berlin techno motif with dynamic accents.
        constexpr std::array<int, 12> notes{48, 48, 55, 51, 48, 60, 55, 48, 51, 55, 58, 55};
        constexpr std::array<double, 12> beats{0.0, 0.75, 1.25, 1.75, 2.5, 3.0, 3.5, 4.0, 4.75, 5.25, 6.0, 6.75};
        constexpr std::array<float, 12> vels{0.94f, 0.58f, 0.84f, 0.72f, 0.90f, 0.96f,
                                             0.68f, 0.88f, 0.76f, 0.92f, 0.82f, 0.64f};
        for (std::size_t i = 0; i < notes.size(); ++i)
            addNote(beats[i], 0.36, notes[i], vels[i]);
    } else if (phrase == "idm" || phrase == "pluck" || phrase == "arp") {
        // Elastic percussive IDM / deconstructed-club scatter across octaves & velocities.
        constexpr std::array<int, 12> notes{53, 65, 60, 72, 58, 70, 56, 68, 51, 63, 67, 75};
        constexpr std::array<double, 12> beats{0.0, 0.5, 0.875, 1.5, 2.0, 2.625, 3.25, 3.75, 4.5, 5.0, 5.75, 6.5};
        for (std::size_t i = 0; i < notes.size(); ++i) {
            const float vel = (i % 3 == 0) ? 0.95f : ((i % 2 == 0) ? 0.78f : 0.60f);
            addNote(beats[i], 0.34, notes[i], vel);
        }
    } else if (phrase == "seq" || phrase == "sequence") {
        // Held 2-bar / 4-bar root notes so tempo-synced 1-, 2-, and 4-bar internal sequences groove in full!
        addNote(0.0, 7.85, 48, 0.90f);
        addNote(8.0, 7.85, 43, 0.88f);
    } else if (phrase == "lead") {
        // Expressive melodic solo line with overlapping legato glides and dynamic velocity.
        addNote(0.0, 1.15, 65, 0.88f);
        addNote(1.0, 0.65, 68, 0.76f);
        addNote(1.5, 1.20, 72, 0.94f);
        addNote(2.5, 1.65, 70, 0.86f);
        addNote(4.25, 1.25, 67, 0.80f);
        addNote(5.5, 2.00, 65, 0.90f);
    } else { // bass / neuro
        // Weighty sub-anchored neuro/halftime bassline spanning F1..C2.
        addNote(0.0, 1.80, 41, 0.92f);
        addNote(2.0, 0.85, 44, 0.84f);
        addNote(3.0, 0.95, 48, 0.90f);
        addNote(4.0, 1.85, 39, 0.94f);
        addNote(6.0, 1.60, 41, 0.88f);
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
    std::string phrase = "keys";
    double sr = 48000.0;
    double bpm = 128.0;
    double durationSec = 4.2;
    int osOverride = 0;
    float wheel = 0.0f;
    float pressure = 0.0f;
    float slide = 0.0f;
    float morphOverride = -1.0f;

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
        else if (arg == "--pressure")
            pressure = std::stof(next());
        else if (arg == "--slide")
            slide = std::stof(next());
        else if (arg == "--morph")
            morphOverride = std::stof(next());
        else if (outPath == "out.wav" && !arg.empty() && arg[0] != '-')
            outPath = arg;
    }

    vt::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream ifs(presetPath);
        if (!ifs) {
            std::cerr << "Could not open preset: " << presetPath << "\n";
            return 1;
        }
        std::ostringstream ss;
        ss << ifs.rdbuf();
        std::string err;
        auto parsed = vt::parsePreset(ss.str(), &err);
        if (!parsed) {
            std::cerr << "Preset parse error: " << err << "\n";
            return 1;
        }
        preset = std::move(*parsed);
    }

    if (morphOverride >= 0.0f)
        preset.params[vt::ParamId::morph] = std::clamp(morphOverride, 0.0f, 1.0f);

    vt::Engine engine;
    engine.prepare(sr, 256);
    if (osOverride > 0)
        engine.setOversamplingOverride(osOverride);
    engine.setRoutes(preset.routes);
    engine.setModCurves(preset.curves);
    engine.setFreeCurves(preset.freeCurves);
    engine.setVoicing(static_cast<vt::VoiceMode>(preset.params.choice(vt::ParamId::voiceMode)),
                      static_cast<vt::GlideMode>(preset.params.choice(vt::ParamId::glideMode)));

    const int totalSamples = std::max(256, static_cast<int>(std::llround(durationSec * sr)));
    std::vector<float> outL(static_cast<std::size_t>(totalSamples), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(totalSamples), 0.0f);

    const auto events = buildPhrase(phrase, sr, bpm, durationSec);
    std::size_t evIdx = 0;

    vt::Expression expr{};
    expr.modWheel = std::clamp(wheel, 0.0f, 1.0f);
    expr.pressure = std::clamp(pressure, 0.0f, 1.0f);
    expr.slide = std::clamp(slide, -1.0f, 1.0f);
    vt::Transport tr{};
    tr.bpm = bpm;
    tr.playing = true;

    constexpr int kBlock = 128;
    int pos = 0;
    while (pos < totalSamples) {
        const int nextBlock = std::min(kBlock, totalSamples - pos);
        int step = nextBlock;
        if (evIdx < events.size() && events[evIdx].sample > pos && events[evIdx].sample < pos + step)
            step = events[evIdx].sample - pos;

        while (evIdx < events.size() && events[evIdx].sample <= pos) {
            if (events[evIdx].on)
                engine.noteOn(events[evIdx].note, events[evIdx].vel, 1);
            else
                engine.noteOff(events[evIdx].note, 1);
            ++evIdx;
        }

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
