// SPDX-License-Identifier: GPL-3.0-or-later
#include "cn/engine.h"
#include "cn/preset.h"
#include "showcase_common.h"
#include "tf/engine.h"
#include "tf/preset.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <vector>

namespace hba::showcase {

namespace {

// A note the engine hears: with Follow on, held notes set the target (for Harmonics, the lowest is the fundamental).
struct KeyNote {
    double beat;
    double beats;
    int note;
};

// `audio` through a Continuum preset on the grid: the engine's latency is taken off the front, so the clip stays in
// time with its source. `automate` sets parameters by how far through the clip it is; `sidechain`, when given, is
// what a Sidechain target listens to.
std::vector<float> processWithContinuum(const fs::path& presetPath, double bpm, std::vector<float> audio,
                                        const std::function<void(cn::Params&, double prog)>& automate,
                                        const std::vector<KeyNote>& keys = {},
                                        const std::vector<float>& sidechain = {}) {
    std::string error;
    const auto parsed = cn::parsePreset(readTextFile(presetPath), &error);
    if (!parsed)
        throw std::runtime_error("Bad Continuum preset: " + presetPath.string() + ": " + error);
    cn::Params params = parsed->params;

    cn::Engine engine;
    engine.prepare(kSr, kBlock);
    engine.setRoutes(parsed->routes);
    engine.setModCurves(parsed->curves);
    const int latency = engine.latencySamples();

    const int clipFrames = static_cast<int>(audio.size() / 2);
    const int totalFrames = clipFrames + latency;
    const double beatsPerSample = bpm / 60.0 / kSr;
    std::vector<float> out(audio.size(), 0.0f);
    std::vector<float> bufL(kBlock), bufR(kBlock), scL(kBlock), scR(kBlock);
    const bool hasSidechain = !sidechain.empty();

    for (int pos = 0; pos < totalFrames; pos += kBlock) {
        const int n = std::min(kBlock, totalFrames - pos);
        const double beat = static_cast<double>(pos) * beatsPerSample;
        const double nextBeat = static_cast<double>(pos + n) * beatsPerSample;
        if (automate)
            automate(params, std::min(1.0, static_cast<double>(pos) / static_cast<double>(clipFrames)));
        for (const KeyNote& k : keys) {
            if (k.beat + k.beats >= beat && k.beat + k.beats < nextBeat)
                engine.noteOff(k.note);
            if (k.beat >= beat && k.beat < nextBeat)
                engine.noteOn(k.note);
        }
        for (int i = 0; i < n; ++i) {
            const auto at = static_cast<std::size_t>(pos + i);
            const bool inClip = pos + i < clipFrames;
            bufL[static_cast<std::size_t>(i)] = inClip ? audio[at * 2u] : 0.0f;
            bufR[static_cast<std::size_t>(i)] = inClip ? audio[at * 2u + 1u] : 0.0f;
            const bool inSidechain = hasSidechain && at * 2u + 1u < sidechain.size();
            scL[static_cast<std::size_t>(i)] = inSidechain ? sidechain[at * 2u] : 0.0f;
            scR[static_cast<std::size_t>(i)] = inSidechain ? sidechain[at * 2u + 1u] : 0.0f;
        }
        engine.process(params, {bpm, beat, true}, bufL.data(), bufR.data(), n, hasSidechain ? scL.data() : nullptr,
                       hasSidechain ? scR.data() : nullptr);
        for (int i = 0; i < n; ++i) {
            const int at = pos + i - latency;
            if (at < 0 || at >= clipFrames)
                continue;
            out[static_cast<std::size_t>(at) * 2u] = bufL[static_cast<std::size_t>(i)];
            out[static_cast<std::size_t>(at) * 2u + 1u] = bufR[static_cast<std::size_t>(i)];
        }
    }
    return out;
}

// Notes on the lush saw synth, each its own event: a lead with a quick attack, stabs, or held chords.
std::vector<float> renderNotes(double bpm, int bars, const std::vector<NoteEvent>& notes, double attackSec,
                               double releaseSec, double cutoffHz, double roomWet) {
    const int totalFrames = static_cast<int>(std::llround((4.0 * bars * 60.0 / bpm) * kSr));
    std::vector<float> out(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    LushMpeSynth synth;
    synth.globalCutoffHz = cutoffHz;
    synth.resonance = 1.0;
    synth.attackSec = attackSec;
    synth.releaseSec = releaseSec;
    const double samplesPerBeat = 60.0 / bpm * kSr;
    for (int i = 0; i < totalFrames; ++i) {
        for (const auto& n : notes) {
            if (i == static_cast<int>(std::llround((n.startBeat + n.durBeats) * samplesPerBeat)))
                synth.noteOff(1, n.note);
            if (i == static_cast<int>(std::llround(n.startBeat * samplesPerBeat)))
                synth.noteOn(1, n.note, n.vel);
        }
        float l = 0.0f, r = 0.0f;
        synth.tick(l, r, static_cast<float>(roomWet));
        out[static_cast<std::size_t>(i) * 2u] = l;
        out[static_cast<std::size_t>(i) * 2u + 1u] = r;
    }
    return out;
}

// One chord a bar, held: `chords[bar]` sounds from the bar's first beat for `beats`. A tone the next chord shares is
// tied over the bar line: struck again, the synth plays it on a second voice at an unrelated phase, and the two
// partly cancel (up to 6 dB here).
std::vector<NoteEvent> heldChords(const std::vector<std::vector<int>>& chords, double beats, float vel = 0.85f) {
    std::vector<NoteEvent> events;
    for (std::size_t bar = 0; bar < chords.size(); ++bar)
        for (int note : chords[bar]) {
            const double start = 4.0 * static_cast<double>(bar);
            auto held = std::find_if(events.begin(), events.end(), [&](const NoteEvent& e) {
                return e.note == note && std::abs(e.startBeat + e.durBeats + (4.0 - beats) - start) < 1e-9;
            });
            if (held != events.end())
                held->durBeats += 4.0;
            else
                events.push_back({start, beats, note, vel, 0.0f});
        }
    return events;
}

void setMacro(cn::Params& p, int number, float value) {
    p[static_cast<cn::ParamId>(static_cast<int>(cn::ParamId::macro1) + number - 1)] = std::clamp(value, 0.0f, 1.0f);
}

// 0 until `from`, 1 by `to`, eased between (both as a share of the clip).
double ramp(double t, double from, double to) { return smoothStep((t - from) / (to - from)); }

} // namespace

void renderContinuumClips(const fs::path& repoRoot, const fs::path& outDir) {
    const fs::path cnDir = repoRoot / "products/continuum/presets";
    const fs::path tfDir = repoRoot / "products/tract-form/presets";

    {
        // A reese walking F, D, A, C, two bars each; F major 7 sits over every one of them. An octave lower, D's
        // harmonics fall closer together than the mover's peak picker can tell apart, and D's bars pass unmoved.
        const std::vector<NoteEvent> walk = {
            {0.0, 7.7, 41, 0.95f, 0.0f},
            {8.0, 7.7, 38, 0.95f, 0.0f},
            {16.0, 7.7, 45, 0.95f, 0.0f},
            {24.0, 7.8, 48, 0.95f, 0.0f},
        };
        auto reese =
            renderTractSequence(tfDir / "24-night-bus.json", 172.0, 8, walk, [](tf::Params& p, tf::Engine&, double) {
                p[tf::ParamId::sequence] = 0.0f;
                p[tf::ParamId::driveAmt] = 0.2f;
            });
        auto wet =
            processWithContinuum(cnDir / "tune-chord-snap.json", 172.0, std::move(reese), [](cn::Params& p, double t) {
                p[cn::ParamId::morph] = static_cast<float>(ramp(t, 0.125, 0.375));
                setMacro(p, 2, static_cast<float>(0.6 * ramp(t, 0.5, 0.875))); // Slide
            });
        emitClip(outDir, "continuum", "01-chord-snap-reese", "Chord Snap", "Tune", 172.0, "F Major",
                 "A reese walking F, D, A and C: Morph rises over bars 2 and 3 and every overtone above Low Guard's "
                 "110 Hz moves onto F major 7, while the sub stays on the played note",
                 std::move(wet), -13.2);
    }

    {
        // G minor chords, one a bar, each melting into G and D.
        const auto chords = heldChords({{43, 55, 58, 62},
                                        {39, 55, 58, 63},
                                        {36, 55, 60, 63},
                                        {38, 54, 57, 62},
                                        {43, 55, 58, 62},
                                        {39, 55, 58, 63},
                                        {41, 57, 60, 65},
                                        {38, 54, 57, 62}},
                                       3.9);
        auto stem = renderNotes(172.0, 8, chords, 0.04, 0.3, 6500.0, 0.2);
        auto wet = processWithContinuum(cnDir / "glide-liquid-fifths.json", 172.0, std::move(stem),
                                        [](cn::Params& p, double t) {
                                            setMacro(p, 2, static_cast<float>(0.7 * ramp(t, 0.5, 0.875))); // Quick
                                        });
        emitClip(outDir, "continuum", "02-liquid-fifths-chords", "Liquid Fifths", "Glide", 172.0, "G Minor",
                 "Held chords in G minor: each new chord is heard, then its partials slide into G and D with a 600 ms "
                 "Glide; Quick shortens the slide over the last four bars",
                 std::move(wet), -15.9);
    }

    {
        // Short stabs on beat 1 and the and of 3, in C: the echoes between them settle into C major 9.
        const std::vector<std::vector<int>> bars = {
            {45, 57, 60, 64, 67}, {41, 57, 60, 64, 65}, {38, 53, 57, 60, 64}, {43, 55, 59, 62, 65},
            {45, 57, 60, 64, 67}, {41, 57, 60, 64, 65}, {38, 53, 57, 60, 64}, {43, 55, 59, 62, 65},
        };
        std::vector<NoteEvent> stabs;
        for (std::size_t bar = 0; bar < bars.size(); ++bar)
            for (int note : bars[bar]) {
                stabs.push_back({4.0 * static_cast<double>(bar), 0.75, note, 0.9f, 0.0f});
                stabs.push_back({4.0 * static_cast<double>(bar) + 2.5, 0.6, note, 0.75f, 0.0f});
            }
        auto stem = renderNotes(172.0, 8, stabs, 0.004, 0.12, 3200.0, 0.0);
        auto wet =
            processWithContinuum(cnDir / "echo-chord-echo.json", 172.0, std::move(stem), [](cn::Params& p, double t) {
                setMacro(p, 2, static_cast<float>(0.15 + 0.6 * ramp(t, 0.0, 0.5))); // Repeats
                setMacro(p, 6, static_cast<float>(0.8 * ramp(t, 0.375, 0.75)));     // Bounce
            });
        emitClip(
            outDir, "continuum", "03-chord-echo-stabs", "Chord Echo", "Echo", 172.0, "C Major",
            "Dry stabs of Am7, Fmaj7, Dm9 and G7 pass unmoved; every dotted-quarter repeat goes back through the "
            "mover and settles into C major 9, while Repeats lengthens the trail and Bounce throws it side to side",
            std::move(wet), -13.6);
    }

    {
        // A mono lead on E minor 7's tones, so the melody keeps its notes and the voices make the chords.
        const std::vector<NoteEvent> lead = {
            {0.0, 1.4, 64, 0.9f, 0.0f},   {1.5, 0.45, 67, 0.8f, 0.0f},  {2.0, 1.9, 71, 0.9f, 0.0f},
            {4.0, 0.9, 74, 0.85f, 0.0f},  {5.0, 0.9, 71, 0.8f, 0.0f},   {6.0, 1.9, 67, 0.85f, 0.0f},
            {8.0, 1.4, 67, 0.9f, 0.0f},   {9.5, 0.45, 71, 0.8f, 0.0f},  {10.0, 1.9, 76, 0.9f, 0.0f},
            {12.0, 0.9, 74, 0.85f, 0.0f}, {13.0, 0.9, 71, 0.8f, 0.0f},  {14.0, 1.9, 62, 0.85f, 0.0f},
            {16.0, 1.4, 64, 0.9f, 0.0f},  {17.5, 0.45, 67, 0.8f, 0.0f}, {18.0, 1.9, 71, 0.9f, 0.0f},
            {20.0, 0.9, 79, 0.85f, 0.0f}, {21.0, 0.9, 76, 0.8f, 0.0f},  {22.0, 1.9, 74, 0.85f, 0.0f},
            {24.0, 1.4, 71, 0.9f, 0.0f},  {25.5, 0.45, 74, 0.8f, 0.0f}, {26.0, 1.9, 67, 0.9f, 0.0f},
            {28.0, 3.8, 64, 0.9f, 0.0f},
        };
        auto stem = renderNotes(172.0, 8, lead, 0.01, 0.25, 4200.0, 0.12);
        auto wet = processWithContinuum(cnDir / "stack-strummed-glass.json", 172.0, std::move(stem),
                                        [](cn::Params& p, double t) {
                                            setMacro(p, 2, static_cast<float>(0.7 * ramp(t, 0.25, 0.75))); // Strum
                                        });
        emitClip(outDir, "continuum", "04-strummed-glass-lead", "Strummed Glass", "Stack", 172.0, "E Minor",
                 "A mono saw lead on E minor 7's tones: each partial is also sung at a seventh chord's tones an octave "
                 "up, the voices strummed further apart as Strum rises",
                 std::move(wet), -17.0);
    }

    {
        // A pad in A minor; the held bass notes, read by Follow, set the harmonic series the pad's partials gather on.
        // D minor's third sits high: the synth's sub an octave below an F4 would be out of reach of every harmonic of
        // D.
        const auto chords = heldChords({{57, 60, 64, 67},
                                        {57, 60, 64, 67},
                                        {53, 57, 60, 64},
                                        {53, 57, 60, 64},
                                        {50, 57, 72, 77},
                                        {50, 57, 72, 77},
                                        {52, 56, 59, 64},
                                        {52, 56, 59, 64}},
                                       4.0, 0.8f);
        auto stem = renderNotes(172.0, 8, chords, 0.15, 0.6, 5200.0, 0.25);
        const std::vector<KeyNote> bass = {{0.0, 7.9, 45}, {8.0, 7.9, 41}, {16.0, 7.9, 38}, {24.0, 7.9, 40}};
        auto wet = processWithContinuum(
            cnDir / "harmonics-harmonic-lens.json", 172.0, std::move(stem),
            [](cn::Params& p, double t) {
                p[cn::ParamId::morph] = static_cast<float>(0.4 + 0.6 * ramp(t, 0.0, 0.25));
                setMacro(p, 3, static_cast<float>(0.5 * ramp(t, 0.0, 0.375)));   // Spread
                setMacro(p, 4, static_cast<float>(0.6 * ramp(t, 0.625, 0.875))); // Hollow
            },
            bass);
        emitClip(outDir, "continuum", "05-harmonic-lens-pad", "Harmonic Lens", "Harmonics", 172.0, "A Minor",
                 "A saw pad with the target on MIDI Notes and A, F, D and E held: its partials gather on each note's "
                 "harmonic series, from further away as Spread widens Reach, and Hollow fades the even harmonics "
                 "down over the last bars",
                 std::move(wet), -16.2);
    }

    {
        // A drone on F that never changes chord, and a progression on the sidechain it borrows from.
        const std::vector<NoteEvent> drone = {{0.0, 31.8, 41, 0.9f, 0.0f}};
        auto stem = renderHeldNotes(172.0, 8, drone, {7, 12, 19, 24}, 7000.0, 0.18);
        const auto progression = heldChords({{53, 56, 60, 63},
                                             {53, 56, 60, 63},
                                             {49, 53, 56, 60},
                                             {49, 53, 56, 60},
                                             {46, 49, 53, 56},
                                             {46, 49, 53, 56},
                                             {48, 52, 55, 58},
                                             {48, 52, 55, 58}},
                                            3.95, 0.85f);
        auto key = renderNotes(172.0, 8, progression, 0.02, 0.3, 4000.0, 0.0);
        auto wet = processWithContinuum(
            cnDir / "sidechain-borrowed-chord.json", 172.0, std::move(stem),
            [](cn::Params& p, double t) { p[cn::ParamId::morph] = static_cast<float>(ramp(t, 0.0, 0.25)); }, {}, key);
        emitClip(outDir, "continuum", "06-borrowed-chord-drone", "Borrowed Chord", "Sidechain", 172.0, "F Minor",
                 "A saw drone of F and C, with Fm7, Dbmaj7, Bbm7 and C7 played only on the sidechain: the drone's "
                 "partials move toward the sidechain's, so it takes on the chords' Db, Bb and E",
                 std::move(wet), -15.6);
    }
}

} // namespace hba::showcase
