// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI audio renderer for Varactor (macro_audit.py, ear-checks, showcase clips, and benchmarks).
#include "vr/engine.h"
#include "vr/preset.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <array>
#include <cmath>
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
    float vel = 0.85f;
};

std::vector<NoteEvent> buildPhrase(const std::string& phrase, double sr, double bpm, double durationSec) {
    std::vector<NoteEvent> ev;
    const double beatSec = 60.0 / bpm;
    const int maxS = std::max(128, static_cast<int>(std::llround(durationSec * sr)) - 64);

    auto addNote = [&](double startBeat, double lenBeats, int note, float vel) {
        const int sOn = static_cast<int>(std::llround(startBeat * beatSec * sr));
        const int sOff = static_cast<int>(std::llround((startBeat + lenBeats) * beatSec * sr));
        if (sOn < maxS) {
            ev.push_back({sOn, true, note, vel});
            ev.push_back({std::min(sOff, maxS), false, note, 0.0f});
        }
    };

    if (phrase == "seq" || phrase == "sequence") {
        // Hold root C3 for bar 1-2 then F2 for bar 3-4 so internal 16/32-step polymetric sequences groove cleanly!
        addNote(0.0, 7.85, 48, 0.90f);
        addNote(8.0, 7.85, 43, 0.88f);
    } else if (phrase == "arp" || phrase == "arpeggio") {
        // Hold lush minor-9th chord shapes so Arp and Arp+Lock dance across octaves!
        for (int n : {48, 51, 55, 58, 62})
            addNote(0.0, 3.85, n, 0.86f);
        for (int n : {46, 50, 53, 57, 60})
            addNote(4.0, 3.85, n, 0.84f);
        for (int n : {44, 48, 51, 55, 58})
            addNote(8.0, 7.85, n, 0.86f);
    } else if (phrase == "chord" || phrase == "pad") {
        for (int n : {48, 55, 58, 62, 67})
            addNote(0.0, 3.7, n, 0.80f);
        for (int n : {46, 53, 57, 60, 65})
            addNote(4.0, 3.7, n, 0.78f);
    } else if (phrase == "acid" || phrase == "techno") {
        // Syncopated 16th-note acid/Berlin techno line with slides & accents (vel >= 0.92 triggers wow-cap accent!).
        constexpr std::array<int, 16> notes{36, 36, 48, 36, 39, 43, 46, 36, 36, 48, 51, 48, 43, 39, 41, 34};
        constexpr std::array<double, 16> beats{0.0, 0.5, 0.75, 1.25, 1.75, 2.25, 2.75, 3.25,
                                               4.0, 4.5, 5.0,  5.5,  6.0,  6.5,  7.0,  7.5};
        constexpr std::array<float, 16> vels{0.96f, 0.65f, 0.88f, 0.72f, 0.95f, 0.74f, 0.86f, 0.70f,
                                             0.92f, 0.98f, 0.76f, 0.84f, 0.96f, 0.72f, 0.82f, 0.94f};
        for (std::size_t i = 0; i < notes.size(); ++i) {
            const double len = (i == 2 || i == 6 || i == 9 || i == 13) ? 0.55 : 0.32;
            addNote(beats[i], len, notes[i], vels[i]);
        }
    } else if (phrase == "pluck" || phrase == "westcoast" || phrase == "idm") {
        // Elastic West Coast LPG bongo / melodic percussion scatter across octaves & dynamics.
        constexpr std::array<int, 14> notes{48, 60, 55, 67, 51, 63, 58, 70, 48, 62, 55, 65, 51, 67};
        constexpr std::array<double, 14> beats{0.0, 0.5, 0.875, 1.5,  2.0,  2.5, 3.0,
                                               3.5, 4.0, 4.625, 5.25, 5.75, 6.5, 7.25};
        for (std::size_t i = 0; i < notes.size(); ++i) {
            const float vel = (i % 3 == 0) ? 0.96f : ((i % 2 == 0) ? 0.78f : 0.62f);
            addNote(beats[i], 0.28, notes[i], vel);
        }
    } else if (phrase == "lead") {
        addNote(0.0, 1.15, 60, 0.90f);
        addNote(1.0, 0.70, 63, 0.80f);
        addNote(1.5, 1.25, 67, 0.96f);
        addNote(2.5, 1.65, 65, 0.86f);
        addNote(4.25, 1.25, 62, 0.82f);
        addNote(5.5, 2.10, 60, 0.92f);
    } else if (phrase == "keys") {
        for (int n : {48, 55, 58, 62})
            addNote(0.0, 0.95, n, 0.88f);
        for (int n : {48, 55, 58, 62})
            addNote(1.5, 0.65, n, 0.68f);
        for (int n : {51, 58, 62, 65})
            addNote(2.75, 1.15, n, 0.94f);
        for (int n : {46, 53, 57, 60})
            addNote(4.5, 1.45, n, 0.84f);
        for (int n : {48, 55, 60, 63})
            addNote(6.25, 1.40, n, 0.88f);
    } else { // bass / neuro
        addNote(0.0, 1.80, 36, 0.94f);
        addNote(2.0, 0.85, 39, 0.84f);
        addNote(3.0, 0.95, 43, 0.92f);
        addNote(4.0, 1.85, 34, 0.96f);
        addNote(6.0, 1.65, 36, 0.88f);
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
    std::string phrase = "auto";
    double sr = 48000.0;
    double bpm = 132.0;
    double durationSec = 4.0;
    bool hasSeconds = false;
    double bars = 0.0;
    int osOverride = 0;
    float wheel = 0.0f;
    float pressure = 0.0f;
    float slide = 0.0f;
    bool doPing = false;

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
        else if (arg == "--seconds") {
            durationSec = std::stod(next());
            hasSeconds = true;
        } else if (arg == "--bars")
            bars = std::stod(next());
        else if (arg == "--os")
            osOverride = std::stoi(next());
        else if (arg == "--wheel")
            wheel = std::stof(next());
        else if (arg == "--pressure")
            pressure = std::stof(next());
        else if (arg == "--slide")
            slide = std::stof(next());
        else if (arg == "--ping")
            doPing = true;
        else if (outPath == "out.wav" && !arg.empty() && arg[0] != '-')
            outPath = arg;
    }

    if (bars > 0.0 && !hasSeconds)
        durationSec = bars * 4.0 * (60.0 / std::clamp(bpm, vr::kMinBpm, vr::kMaxBpm));

    vr::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream ifs(presetPath);
        if (!ifs) {
            std::cerr << "Could not open preset: " << presetPath << "\n";
            return 1;
        }
        std::ostringstream ss;
        ss << ifs.rdbuf();
        std::string err;
        auto parsed = vr::parsePreset(ss.str(), &err);
        if (!parsed) {
            std::cerr << "Preset parse error: " << err << "\n";
            return 1;
        }
        preset = std::move(*parsed);
    }

    // Auto-select the ideal audition phrase for sequencer/arp presets if not explicitly forced.
    std::string activePhrase = phrase;
    if (activePhrase == "auto") {
        const auto sm = static_cast<vr::SeqMode>(preset.params.choice(vr::ParamId::seqMode));
        if (sm == vr::SeqMode::seq)
            activePhrase = "seq";
        else if (sm == vr::SeqMode::arp || sm == vr::SeqMode::arpLock)
            activePhrase = "arp";
        else
            activePhrase = "acid";
    }

    vr::Engine engine;
    engine.prepare(sr, 256);
    if (osOverride > 0)
        engine.setOversamplingOverride(osOverride);
    engine.setRoutes(preset.routes);
    engine.setModCurves(preset.curves);
    engine.setSequence(preset.sequence);
    engine.syncParams(preset.params);

    const int totalSamples = std::max(256, static_cast<int>(std::llround(durationSec * sr)));
    std::vector<float> outL(static_cast<std::size_t>(totalSamples), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(totalSamples), 0.0f);

    const auto events = buildPhrase(activePhrase, sr, bpm, durationSec);
    std::size_t evIdx = 0;

    vr::Expression expr{};
    expr.modWheel = std::clamp(wheel, 0.0f, 1.0f);
    expr.pressure = std::clamp(pressure, 0.0f, 1.0f);
    expr.slide = std::clamp(slide, -1.0f, 1.0f);
    vr::Transport tr{};
    tr.bpm = bpm;
    tr.playing = true;

    if (doPing)
        engine.triggerPing(1.0f);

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
