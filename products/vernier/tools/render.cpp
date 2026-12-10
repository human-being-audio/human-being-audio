// SPDX-License-Identifier: AGPL-3.0-or-later
// Offline CLI audio renderer for Vernier (macro_audit.py, ear-checks, showcase clips, and benchmarks).
#include "vn/engine.h"
#include "vn/preset.h"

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
    } else if (phrase == "pluck" || phrase == "arp") {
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
    } else if (phrase == "hold") {
        // One key held for the whole clip: a loop on one key, as Time plays it.
        addNote(0.0, durationSec / beatSec, 60, 0.85f);
    } else if (phrase == "break") {
        // Slice mode: a chopped two-bar break over the first eight slices, rearranged and rolled, played twice.
        constexpr std::array<int, 32> order{0, -1, 2, -1, 4, -1, 6, 7,  0, 1, -1, 3,  4, 4, 6, 5,
                                            0, -1, 2, 3,  4, -1, 6, -1, 1, 1, 2,  -1, 4, 5, 4, 4};
        for (int rep = 0; rep < 2; ++rep)
            for (std::size_t i = 0; i < order.size(); ++i)
                if (order[i] >= 0)
                    addNote(8.0 * rep + 0.25 * static_cast<double>(i), 0.24, 60 + order[i],
                            i % 4 == 0 ? 0.95f : (i % 2 == 0 ? 0.80f : 0.62f));
    } else if (phrase == "garage") {
        // Two-step stabs, swung, one key each (a chord sample plays its own chord), over three bars.
        constexpr std::array<double, 6> at{0.5, 1.25, 2.0, 2.75, 3.5, 3.83};
        constexpr std::array<int, 3> roots{60, 56, 58};
        for (int bar = 0; bar < 3; ++bar)
            for (std::size_t i = 0; i < at.size(); ++i)
                addNote(4.0 * bar + at[i], 0.22, roots[static_cast<std::size_t>(bar)] + (i == 4 ? 3 : 0),
                        i % 2 == 0 ? 0.9f : 0.72f);
    } else if (phrase == "techno") {
        // Off-beat stabs, one key each, with a sixteenth pickup closing every bar, over three bars.
        constexpr std::array<int, 3> roots{60, 58, 63};
        for (int bar = 0; bar < 3; ++bar) {
            const int root = roots[static_cast<std::size_t>(bar)];
            for (int beat = 0; beat < 4; ++beat)
                addNote(4.0 * bar + beat + 0.5, 0.2, root, 0.86f);
            addNote(4.0 * bar + 3.75, 0.12, root, 0.66f);
        }
    } else if (phrase == "footwork") {
        // Triplet chops of two slices over three bars, a gap every two beats, and a roll into the end.
        for (int i = 0; i < 36; ++i) {
            if (i % 6 == 4)
                continue;
            addNote(static_cast<double>(i) / 3.0, 0.28, (i / 6) % 2 == 0 ? 60 : 63, i % 3 == 0 ? 0.92f : 0.7f);
        }
        for (int i = 0; i < 12; ++i)
            addNote(12.0 + 0.25 * i, 0.12, 60, 0.6f + 0.03f * static_cast<float>(i));
    } else if (phrase == "drone") {
        // One held note: the source as its loop plays it.
        addNote(0.0, durationSec / beatSec, 48, 0.85f);
    } else { // bass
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
    std::string phrase = "keys";
    double sr = 48000.0;
    double bpm = 128.0;
    double durationSec = 4.2;
    int osOverride = 0;
    float wheel = 0.0f;
    // --macro K:FROM:TO moves macro K (1..8) from FROM to TO across the clip.
    struct MacroMove {
        int k = 0;
        float from = 0.0f, to = 0.0f;
    };
    std::vector<MacroMove> moves;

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
        else if (arg == "--macro") {
            MacroMove m;
            const std::string spec = next();
            const auto c1 = spec.find(':');
            const auto c2 = c1 == std::string::npos ? c1 : spec.find(':', c1 + 1);
            bool ok = c2 != std::string::npos;
            try {
                if (ok) {
                    m.k = std::stoi(spec.substr(0, c1));
                    m.from = std::stof(spec.substr(c1 + 1, c2 - c1 - 1));
                    m.to = std::stof(spec.substr(c2 + 1));
                }
            } catch (const std::exception&) {
                ok = false;
            }
            if (ok && m.k >= 1 && m.k <= 8)
                moves.push_back(m);
            else {
                std::cerr << "--macro wants K:FROM:TO with K from 1 to 8\n";
                return 1;
            }
        } else if (outPath == "out.wav" && !arg.empty() && arg[0] != '-')
            outPath = arg;
    }

    vn::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream ifs(presetPath);
        if (!ifs) {
            std::cerr << "Could not open preset: " << presetPath << "\n";
            return 1;
        }
        std::ostringstream ss;
        ss << ifs.rdbuf();
        std::string err;
        auto parsed = vn::parsePreset(ss.str(), &err);
        if (!parsed) {
            std::cerr << "Preset parse error: " << err << "\n";
            return 1;
        }
        preset = std::move(*parsed);
    }

    vn::Engine engine;
    engine.prepare(sr, 256);
    if (osOverride > 0)
        engine.setOversamplingOverride(osOverride);
    engine.setRoutes(preset.routes);
    engine.setModCurves(preset.curves);
    engine.setVoicing(static_cast<vn::VoiceMode>(preset.params.choice(vn::ParamId::voiceMode)),
                      static_cast<vn::GlideMode>(preset.params.choice(vn::ParamId::glideMode)));

    const int totalSamples = std::max(256, static_cast<int>(std::llround(durationSec * sr)));
    std::vector<float> outL(static_cast<std::size_t>(totalSamples), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(totalSamples), 0.0f);

    const auto events = buildPhrase(phrase, sr, bpm, durationSec);
    std::size_t evIdx = 0;

    vn::Expression expr{};
    expr.modWheel = std::clamp(wheel, 0.0f, 1.0f);
    vn::Transport tr{};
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
        const float along = static_cast<float>(pos) / static_cast<float>(totalSamples);
        for (const auto& m : moves)
            preset.params[static_cast<vn::ParamId>(static_cast<int>(vn::ParamId::macro1) + m.k - 1)] =
                m.from + (m.to - m.from) * along;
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
