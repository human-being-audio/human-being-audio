// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI audio renderer for Apside (macro_audit.py, ear-checks, showcase clips, and benchmarks).
#include "aps/engine.h"
#include "aps/preset.h"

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
        for (int n : {48, 55, 58, 62, 67})
            addNote(0.0, 3.6, n, 0.78f);
        for (int n : {46, 53, 57, 60, 65})
            addNote(4.0, 3.6, n, 0.76f);
    } else if (phrase == "pluck" || phrase == "arp") {
        constexpr std::array<int, 12> notes{48, 55, 58, 62, 67, 62, 58, 55, 46, 53, 57, 60};
        for (std::size_t i = 0; i < notes.size(); ++i) {
            const float vel = (i % 4 == 0) ? 0.92f : ((i % 2 == 0) ? 0.78f : 0.64f);
            addNote(static_cast<double>(i) * 0.5, 0.36, notes[i], vel);
        }
    } else if (phrase == "lead") {
        addNote(0.0, 1.1, 60, 0.88f);
        addNote(1.0, 0.6, 63, 0.82f);
        addNote(1.5, 1.1, 67, 0.90f);
        addNote(2.5, 1.6, 65, 0.85f);
        addNote(4.25, 1.2, 62, 0.84f);
        addNote(5.5, 2.0, 60, 0.86f);
    } else { // bass / neuro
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
    }

    aps::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream ifs(presetPath);
        if (!ifs) {
            std::cerr << "Could not open preset: " << presetPath << "\n";
            return 1;
        }
        std::ostringstream ss;
        ss << ifs.rdbuf();
        std::string err;
        auto parsed = aps::parsePreset(ss.str(), &err);
        if (!parsed) {
            std::cerr << "Preset parse error: " << err << "\n";
            return 1;
        }
        preset = std::move(*parsed);
    }

    aps::Engine engine;
    engine.prepare(sr, 256);
    if (osOverride > 0)
        engine.setOversamplingOverride(osOverride);
    engine.setRoutes(preset.routes);
    engine.setModCurves(preset.curves);
    engine.setVoicing(static_cast<aps::VoiceMode>(preset.params.choice(aps::ParamId::voiceMode)),
                      static_cast<aps::GlideMode>(preset.params.choice(aps::ParamId::glideMode)));

    const int totalSamples = std::max(256, static_cast<int>(std::llround(durationSec * sr)));
    std::vector<float> outL(static_cast<std::size_t>(totalSamples), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(totalSamples), 0.0f);

    const auto events = buildPhrase(phrase, sr, bpm, durationSec);
    std::size_t evIdx = 0;

    aps::Expression expr{};
    expr.modWheel = std::clamp(wheel, 0.0f, 1.0f);
    aps::Transport tr{};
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
