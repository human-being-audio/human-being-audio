// SPDX-License-Identifier: GPL-3.0-or-later
#include "showcase_common.h"
#include "pv/engine.h"
#include "pv/preset.h"
#include "tf/engine.h"
#include "tf/preset.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <stdexcept>
#include <vector>

namespace hba::showcase {

// ============================================================================
// 9. PRISM VEIN (6 clips: real instruments coloured, the source kept up front, no drums)
// ============================================================================
namespace {

using Chord = std::vector<int>;

// One chord or note group held for `beats`, then the next.
struct HeldGroup {
    double startBeat;
    double durBeats;
    Chord notes;
    double vel = 0.88;
};

std::vector<float> renderSynthGroups(double bpm, int bars, const std::vector<HeldGroup>& groups, double cutoffHz,
                                     double attackSec, double releaseSec, double roomWet) {
    const int totalFrames = static_cast<int>(std::llround((4.0 * bars * 60.0 / bpm) * kSr));
    std::vector<float> out(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    LushMpeSynth synth;
    synth.globalCutoffHz = cutoffHz;
    synth.resonance = 0.9;
    synth.attackSec = attackSec;
    synth.releaseSec = releaseSec;
    const double samplesPerBeat = 60.0 / bpm * kSr;
    for (int i = 0; i < totalFrames; ++i) {
        for (const auto& g : groups) {
            const int on = static_cast<int>(std::llround(g.startBeat * samplesPerBeat));
            const int off = static_cast<int>(std::llround((g.startBeat + g.durBeats) * samplesPerBeat));
            if (i == on) {
                for (int n : g.notes)
                    synth.noteOn(1, n, g.vel);
            } else if (i == off) {
                for (int n : g.notes)
                    synth.noteOff(1, n);
            }
        }
        float l = 0.0f, r = 0.0f;
        synth.tick(l, r, static_cast<float>(roomWet));
        out[static_cast<std::size_t>(i) * 2u] = l;
        out[static_cast<std::size_t>(i) * 2u + 1u] = r;
    }
    return out;
}

// Runs a stereo source through Prism Vein with its own preset (its chords, routes, curves and macros), optional MIDI
// chords (one entry per `chordBeats`; without them the preset's progression steps with the bars), a setup override
// and per-block automation. The engine's latency is compensated so the result stays on the source's grid.
std::vector<float> processWithPrismVein(const fs::path& presetPath, double bpm, const std::vector<float>& audio,
                                        const std::vector<Chord>& chords, double chordBeats,
                                        const std::function<void(pv::Params&)>& setup,
                                        const std::function<void(pv::Params&, double prog)>& automate) {
    std::string err;
    const auto parsed = pv::parsePresetJson(readTextFile(presetPath), &err);
    if (!parsed)
        throw std::runtime_error("Bad PV preset: " + presetPath.string() + " " + err);
    pv::Params params = parsed->params;
    params.set(pv::ParamId::demo, 0.0f);
    if (setup)
        setup(params);

    auto engine = std::make_unique<pv::Engine>();
    engine->setParams(params);
    engine->prepare(kSr, kBlock, pv::qualityFactor(params));
    engine->setRoutes(parsed->routes);
    engine->setCurves(parsed->curves);
    engine->setChords(parsed->chords);

    const int frames = static_cast<int>(audio.size() / 2);
    const int latency = std::max(0, engine->latencySamples());
    const int total = frames + latency;
    std::vector<float> out(static_cast<std::size_t>(frames) * 2u, 0.0f);
    std::vector<float> inL(kBlock), inR(kBlock), outL(kBlock), outR(kBlock);
    pv::Transport tr;
    tr.bpm = bpm;
    tr.playing = true;
    int lastChord = -1;
    for (int pos = 0; pos < total; pos += kBlock) {
        const int n = std::min(kBlock, total - pos);
        const double prog = std::min(1.0, static_cast<double>(pos) / static_cast<double>(frames));
        tr.ppq = static_cast<double>(pos) / kSr * (bpm / 60.0);
        engine->setTransport(tr);
        if (!chords.empty()) {
            const int idx = std::min(static_cast<int>(chords.size()) - 1, static_cast<int>(tr.ppq / chordBeats));
            if (idx != lastChord) {
                engine->allNotesOff();
                for (int note : chords[static_cast<std::size_t>(idx)])
                    engine->noteOn(note, 0.9f);
                lastChord = idx;
            }
        }
        if (automate) {
            automate(params, prog);
            engine->setParams(params);
        }
        for (int i = 0; i < n; ++i) {
            const int src = pos + i;
            const bool in = src < frames;
            inL[static_cast<std::size_t>(i)] = in ? audio[static_cast<std::size_t>(src) * 2u] : 0.0f;
            inR[static_cast<std::size_t>(i)] = in ? audio[static_cast<std::size_t>(src) * 2u + 1u] : 0.0f;
        }
        engine->process(inL.data(), inR.data(), nullptr, nullptr, outL.data(), outR.data(), n);
        for (int i = 0; i < n; ++i) {
            const int dst = pos + i - latency;
            if (dst >= 0 && dst < frames) {
                out[static_cast<std::size_t>(dst) * 2u] = outL[static_cast<std::size_t>(i)];
                out[static_cast<std::size_t>(dst) * 2u + 1u] = outR[static_cast<std::size_t>(i)];
            }
        }
    }
    return out;
}

// Keep the instrument audible: the preset's colour, a little less of it.
std::function<void(pv::Params&)> colour(float color) {
    return [color](pv::Params& p) { p.set(pv::ParamId::color, color); };
}

} // namespace

void renderPrismVeinClips(const fs::path& repoRoot, const fs::path& outDir) {
    const fs::path pvDir = repoRoot / "products/prism-vein/presets";
    const fs::path tfDir = repoRoot / "products/tract-form/presets";
    constexpr double bpm = 172.0;

    // 1. Iridescent Reese: a held reese through the Lattice, the preset's own progression (F m9, Db maj7, Ab add9,
    //    Eb sus2) stepping with the bars, no MIDI; Bright (macro 1) opens over the clip.
    {
        const std::vector<NoteEvent> reeseNotes = {{0.0, 3.8, 41, 0.92f, 0.0f},  {4.0, 3.8, 37, 0.92f, 0.0f},
                                                   {8.0, 3.8, 44, 0.92f, 0.0f},  {12.0, 3.8, 39, 0.92f, 0.0f},
                                                   {16.0, 3.8, 41, 0.92f, 0.0f}, {20.0, 3.8, 37, 0.92f, 0.0f},
                                                   {24.0, 3.8, 44, 0.92f, 0.0f}, {28.0, 3.9, 39, 0.94f, 0.0f}};
        auto reese = renderTractSequence(tfDir / "coupled-reese.json", bpm, 8, reeseNotes,
                                         [](tf::Params& p, tf::Engine&, double) {
                                             p[tf::ParamId::tract] = 0.0f;
                                             p[tf::ParamId::drive] = 0.2f;
                                         });
        auto wet = processWithPrismVein(
            pvDir / "01-iridescent-nines.json", bpm, reese, {}, 4.0, colour(0.7f),
            [](pv::Params& p, double t) { p.set(pv::ParamId::macro1, lerpF(0.0f, 0.7f, smoothStep(t))); });
        emitClip(outDir, "prism-vein", "01-iridescent-reese", "Iridescent Reese", "Lattice", bpm, "F Minor",
                 "A held reese rung through a resonator at every partial of F m9, Db maj7, Ab add9 and Eb sus2, the "
                 "chords stepping with the bars and Bright opening, the bass kept up front",
                 std::move(wet), -13.2);
    }

    // 2. Silk Strings: a saw pad through the Comb, each chord note a waveguide in tune (D m9, Bb maj7, F maj7,
    //    C add9 a bar each).
    {
        const std::vector<Chord> silk = {
            {50, 57, 60, 64, 65}, {46, 53, 57, 62, 65}, {41, 52, 57, 60, 64}, {48, 55, 62, 64, 67}};
        std::vector<HeldGroup> groups;
        for (int bar = 0; bar < 8; ++bar)
            groups.push_back({4.0 * bar, 3.8, silk[static_cast<std::size_t>(bar % 4)], 0.84});
        auto pad = renderSynthGroups(bpm, 8, groups, 4200.0, 0.18, 0.7, 0.22);
        auto wet = processWithPrismVein(pvDir / "07-silk-strings.json", bpm, pad, {}, 4.0, colour(0.6f), nullptr);
        emitClip(outDir, "prism-vein", "02-silk-strings", "Silk Strings", "Comb", bpm, "D Minor",
                 "A saw pad moving D m9, Bb maj7, F maj7 and C add9, each chord note sung back by a bowed waveguide "
                 "in tune with it",
                 std::move(wet), -13.6);
    }

    // 3. Growl Pit Roller: a rolling reese bassline through the Comb, its in-loop drive (Snarl, macro 2) opening.
    {
        const std::vector<NoteEvent> roller4 = {
            {0.00, 1.45, 29, 1.00f, 0.0f}, {1.75, 0.70, 29, 0.85f, 0.0f}, {2.50, 0.95, 32, 0.92f, 0.0f},
            {3.50, 0.45, 30, 0.86f, 0.0f}, {4.00, 1.45, 29, 1.00f, 0.0f}, {5.75, 0.70, 36, 0.90f, 0.0f},
            {6.50, 0.95, 34, 0.92f, 0.0f}, {7.50, 0.45, 32, 0.86f, 0.0f}, {8.00, 1.45, 29, 1.00f, 0.0f},
            {9.75, 0.70, 39, 0.90f, 0.0f}, {10.50, 0.95, 37, 0.92f, 0.0f}, {11.50, 0.45, 36, 0.86f, 0.0f},
            {12.00, 1.45, 29, 1.00f, 0.0f}, {13.75, 0.70, 32, 0.90f, 0.0f}, {14.50, 0.70, 34, 0.92f, 0.0f},
            {15.25, 0.70, 36, 0.95f, 0.0f}};
        std::vector<NoteEvent> roller;
        for (int r = 0; r < 2; ++r)
            for (auto n : roller4) {
                n.startBeat += 16.0 * r;
                roller.push_back(n);
            }
        auto bass =
            renderTractSequence(tfDir / "coupled-reese.json", bpm, 8, roller, [](tf::Params& p, tf::Engine&, double) {
                p[tf::ParamId::tract] = 0.0f;
                p[tf::ParamId::drive] = 0.24f;
            });
        auto wet =
            processWithPrismVein(pvDir / "13-growl-pit.json", bpm, bass, {}, 4.0, colour(0.7f),
                                 [](pv::Params& p, double t) { p.set(pv::ParamId::macro2, lerpF(0.15f, 0.85f, t)); });
        emitClip(outDir, "prism-vein", "03-growl-pit-roller", "Growl Pit Roller", "Comb", bpm, "F Phrygian",
                 "A rolling reese bassline through tuned combs that saturate inside their loops, the growl opening "
                 "as Snarl turns up",
                 std::move(wet), -13.0);
    }

    // 4. Saw Choir: a Tract Form growl vocoded onto a saw chord bank (F m9, Db maj9, Bb m11, C 7sus4 a bar each).
    {
        const std::vector<NoteEvent> growl = {
            {0.0, 3.6, 29, 0.98f, 0.0f},  {4.0, 1.6, 32, 0.92f, 0.0f},  {6.0, 1.7, 31, 0.92f, -1.0f},
            {8.0, 3.6, 29, 0.98f, 0.0f},  {12.0, 1.6, 36, 0.94f, 0.0f}, {14.0, 1.8, 34, 0.94f, -2.0f},
            {16.0, 3.6, 29, 0.98f, 0.0f}, {20.0, 1.6, 32, 0.92f, 0.0f}, {22.0, 1.7, 31, 0.92f, -1.0f},
            {24.0, 3.6, 29, 0.98f, 0.0f}, {28.0, 3.8, 24, 1.00f, 5.0f}};
        auto bass = renderTractSequence(tfDir / "throat-wobble.json", bpm, 8, growl, nullptr);
        auto wet = processWithPrismVein(
            pvDir / "18-saw-choir.json", bpm, bass, {}, 4.0, colour(0.75f),
            [](pv::Params& p, double t) { p.set(pv::ParamId::macro3, lerpF(0.0f, 0.6f, smoothStep(t))); });
        emitClip(outDir, "prism-vein", "04-saw-choir", "Saw Choir", "Vocoder", bpm, "F Minor",
                 "A wobbling Tract Form growl vocoded onto a bank of saw chords, F m9 to Db maj9, Bb m11 and C 7sus4, "
                 "the shimmer rising",
                 std::move(wet), -13.4);
    }

    // 5. Glass Halo Pluck: a plucked arpeggio with its chords held as MIDI, Freeze singing a halo of them on the
    //    chords' exact partials.
    {
        const std::vector<Chord> arps = {{65, 69, 72, 76, 77, 76, 72, 69},  // F maj7
                                         {60, 62, 67, 72, 74, 72, 67, 62},  // C sus2
                                         {62, 65, 69, 72, 74, 72, 69, 65},  // D m7
                                         {58, 62, 65, 69, 70, 69, 65, 62}}; // Bb maj7
        std::vector<HeldGroup> plucks;
        for (int bar = 0; bar < 8; ++bar)
            for (int s = 0; s < 8; ++s)
                plucks.push_back({bar * 4.0 + s * 0.5,
                                  0.32,
                                  {arps[static_cast<std::size_t>(bar / 2)][static_cast<std::size_t>(s)]},
                                  s % 2 == 0 ? 0.9 : 0.72});
        auto pl = renderSynthGroups(bpm, 8, plucks, 3800.0, 0.004, 0.22, 0.2);
        const std::vector<Chord> held = {{53, 57, 60, 64}, {48, 50, 55}, {50, 53, 57, 60}, {46, 50, 53, 57}};
        auto wet = processWithPrismVein(pvDir / "25-glass-halo.json", bpm, pl, held, 8.0, colour(0.55f), nullptr);
        emitClip(outDir, "prism-vein", "05-glass-halo-pluck", "Glass Halo Pluck", "Freeze", bpm, "F Major",
                 "A plucked arpeggio over F maj7, C sus2, D m7 and Bb maj7 kept dry and clear while Freeze holds a "
                 "halo of it on the held chords' partials",
                 std::move(wet), -14.0);
    }

    // 6. Chord Glue: held saw fifths under a gentle Lattice with the Bark tame calming them, the preset's chords
    //    stepping with the bars.
    {
        std::vector<HeldGroup> fifths;
        const int roots[4] = {41, 37, 44, 39};
        for (int bar = 0; bar < 8; ++bar) {
            const int root = roots[bar % 4];
            fifths.push_back({4.0 * bar, 3.8, {root, root + 7, root + 12}, 0.9});
        }
        auto saws = renderSynthGroups(bpm, 8, fifths, 5200.0, 0.12, 0.6, 0.18);
        auto wet = processWithPrismVein(pvDir / "28-chord-glue.json", bpm, saws, {}, 4.0, nullptr, nullptr);
        emitClip(outDir, "prism-vein", "06-chord-glue", "Chord Glue", "Lattice + Tame", bpm, "F Minor",
                 "Held detuned saw fifths glued by a light Lattice in F m9, Db maj7, Ab and Eb sus2 while the Bark "
                 "tame keeps them smooth",
                 std::move(wet), -13.4);
    }
}

} // namespace hba::showcase
