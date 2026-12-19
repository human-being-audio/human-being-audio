// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "offline.h"

#include "tf/engine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tf::offline {

std::vector<NoteEvent> phrase(const std::string& name, double sampleRate, double bpm, double seconds) {
    std::vector<NoteEvent> ev;
    const double beatSec = 60.0 / bpm;
    auto addNote = [&](double startBeat, double lenBeats, int note, float vel) {
        const int sOn = static_cast<int>(std::llround(startBeat * beatSec * sampleRate));
        const int sOff = static_cast<int>(std::llround((startBeat + lenBeats) * beatSec * sampleRate));
        const int maxS = static_cast<int>(std::llround(seconds * sampleRate)) - 64;
        if (sOn < maxS) {
            ev.push_back({sOn, true, note, vel});
            ev.push_back({std::min(sOff, maxS), false, note, 0.0f});
        }
    };

    if (name == "held") {
        addNote(0., 8., 41, .90f);
    } else if (name == "four-bars") {
        addNote(0., 16., 41, .90f);
    } else if (name == "chord") {
        // Lush Fm9 -> EbMaj9 progression showcasing polyphony, shimmer, and stereo space.
        for (int n : {53, 56, 60, 63, 67})
            addNote(0.0, 3.6, n, 0.78f);
        for (int n : {51, 55, 58, 62, 65})
            addNote(4.0, 3.6, n, 0.76f);
    } else if (name == "keys") {
        // Rhythmic electric-piano / chord-stab comping with velocity dynamics.
        for (int n : {53, 60, 63, 67})
            addNote(0.0, 1.4, n, 0.85f);
        for (int n : {55, 60, 63, 68})
            addNote(1.5, 1.2, n, 0.72f);
        for (int n : {51, 58, 62, 65})
            addNote(3.0, 2.0, n, 0.88f);
        for (int n : {48, 55, 60, 63})
            addNote(5.25, 2.2, n, 0.80f);
    } else if (name == "pluck") {
        // Expressive arpeggiated crystal pluck phrase.
        constexpr std::array<int, 12> notes{53, 60, 63, 67, 70, 67, 63, 60, 51, 58, 62, 65};
        for (std::size_t i = 0; i < notes.size(); ++i) {
            const float vel = (i % 4 == 0) ? 0.92f : ((i % 2 == 0) ? 0.76f : 0.64f);
            addNote(static_cast<double>(i) * 0.5, 0.38, notes[i], vel);
        }
    } else if (name == "lead") {
        // Expressive melodic lead line with overlapping legato notes.
        addNote(0.0, 1.1, 65, 0.88f);
        addNote(1.0, 0.6, 68, 0.82f);
        addNote(1.5, 1.1, 72, 0.90f);
        addNote(2.5, 1.6, 70, 0.85f);
        addNote(4.25, 1.2, 67, 0.84f);
        addNote(5.5, 2.0, 65, 0.86f);
    } else if (name == "bass") {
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

Setup audition(const Preset& preset) {
    const auto played = [](const std::string& category) -> std::string {
        if (category == "Riffs" || category == "Melodies")
            return "held";
        if (category == "Arps" || category == "Pads" || category == "Choirs" || category == "Textures")
            return "chord";
        if (category == "Keys")
            return "keys";
        if (category == "Leads")
            return "lead";
        return "bass";
    };
    Setup setup;
    setup.phrase = played(preset.category);
    setup.bpm = preset.bpm >= 20 ? static_cast<double>(preset.bpm) : 128.0;
    setup.seconds = 8.0 * 60.0 / setup.bpm + 2.0;
    return setup;
}

Take render(const Preset& preset, const Setup& setup) {
    const double sr = setup.sampleRate;
    const auto events = phrase(setup.phrase, sr, setup.bpm, setup.seconds);

    Engine engine;
    engine.prepare(sr, 256);
    if (setup.oversampling > 0)
        engine.setOversamplingOverride(setup.oversampling);
    engine.setDryAudition(setup.dry);
    engine.setRoutes(preset.routes);
    engine.setModCurves(preset.curves);
    engine.setFseq(preset.sequence);
    engine.setVoicing(static_cast<VoiceMode>(preset.params.choice(ParamId::voiceMode)),
                      static_cast<GlideMode>(preset.params.choice(ParamId::glideMode)));

    const int totalSamples = std::max(256, static_cast<int>(std::llround(setup.seconds * sr)));
    Take take;
    take.left.assign(static_cast<std::size_t>(totalSamples), 0.0f);
    take.right.assign(static_cast<std::size_t>(totalSamples), 0.0f);

    std::size_t evIdx = 0;
    Expression expr{};
    expr.modWheel = std::clamp(setup.wheel, 0.0f, 1.0f);
    Transport tr{};
    tr.bpm = setup.bpm;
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
        tr.ppq = (static_cast<double>(pos) / sr) * (setup.bpm / 60.0);
        engine.process(preset.params, tr, expr, take.left.data() + pos, take.right.data() + pos, step);
        take.limiterGrDb = std::min(take.limiterGrDb, engine.telemetry().limiterGrDb);
        pos += step;
    }
    return take;
}

} // namespace tf::offline
