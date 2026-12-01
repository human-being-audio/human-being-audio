// SPDX-License-Identifier: GPL-3.0-or-later
#include "showcase_common.h"

#include "ln/engine.h"
#include "ln/preset.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace hba::showcase {

namespace {

struct ChordEvent {
    double startBeat;
    double durBeats;
    std::vector<int> notes;
    float vel = 0.90f;
};

// Render a mono/legato Lineage 2.0 preset with automatic Gen 2/Gen 3 Strata baking and live automation.
std::vector<float> renderLineageMono(const fs::path& presetPath, double bpm, int bars,
                                     const std::vector<NoteEvent>& notes,
                                     std::function<void(ln::Params&, ln::Engine&, double prog)> automate) {
    const auto parsed = ln::parsePreset(readTextFile(presetPath));
    if (!parsed)
        throw std::runtime_error("Bad Lineage preset: " + presetPath.string());

    ln::Params params = parsed->params;
    ln::PrintBuffer printed;
    const ln::PrintBuffer* printPtr = nullptr;
    if (parsed->autoPrint || params[ln::ParamId::genMix] > 0.01f) {
        ln::Params bakeParams = params;
        for (int m = 0; m < ln::kMacroCount; ++m)
            bakeParams[ln::macroParam(m)] = 0.0f;
        printed = ln::Engine::renderPrint(bakeParams, parsed->routes, parsed->curves, kSr, bpm, parsed->printRoot);
        for (int s = 0; s < parsed->printStacks && printed.valid(); ++s)
            printed = ln::Engine::renderPrint(bakeParams, parsed->routes, parsed->curves, kSr, bpm, parsed->printRoot,
                                              &printed, true);
        printPtr = &printed;
    }

    ln::Engine engine;
    engine.prepare(kSr, kBlock, 4);
    engine.setModCurves(parsed->curves);
    engine.setRoutes(parsed->routes);
    if (printPtr != nullptr && printPtr->valid())
        engine.publishPrint(*printPtr);

    const double totalBeats = 4.0 * bars;
    const int totalFrames = static_cast<int>(std::llround((totalBeats * 60.0 / bpm) * kSr));
    const double beatsPerSample = bpm / 60.0 / kSr;

    std::vector<float> out(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::vector<float> bufL(kBlock), bufR(kBlock);
    int activeIdx = -1;

    for (int pos = 0; pos < totalFrames; pos += kBlock) {
        const int n = std::min(kBlock, totalFrames - pos);
        const double beat = static_cast<double>(pos) * beatsPerSample;
        const double prog = static_cast<double>(pos) / static_cast<double>(totalFrames);

        int found = -1;
        for (int idx = 0; idx < static_cast<int>(notes.size()); ++idx) {
            if (beat >= notes[idx].startBeat && beat < notes[idx].startBeat + notes[idx].durBeats) {
                found = idx;
                break;
            }
        }
        if (found != activeIdx) {
            if (activeIdx >= 0 && found < 0)
                engine.noteOff(notes[activeIdx].note);
            if (found >= 0) {
                engine.pitchBend(0.0f);
                engine.noteOn(notes[found].note, notes[found].vel);
            }
            activeIdx = found;
        }
        if (activeIdx >= 0 && std::abs(notes[activeIdx].bendEndSt) > 0.01f) {
            const double rel = (beat - notes[activeIdx].startBeat) / notes[activeIdx].durBeats;
            const double bendT = smoothStep((rel - 0.35) / 0.65);
            engine.pitchBend(static_cast<float>(notes[activeIdx].bendEndSt * bendT));
        }

        if (automate)
            automate(params, engine, prog);

        engine.process(params, {bpm, beat, true}, bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i) {
            out[static_cast<std::size_t>(pos + i) * 2u] = bufL[i];
            out[static_cast<std::size_t>(pos + i) * 2u + 1u] = bufR[i];
        }
    }
    return out;
}

// Render a polyphonic (Poly 4) Lineage 2.0 preset with automatic Strata baking and chord progression.
std::vector<float> renderLineageChords(const fs::path& presetPath, double bpm, int bars,
                                       const std::vector<ChordEvent>& chords,
                                       std::function<void(ln::Params&, ln::Engine&, double prog)> automate) {
    const auto parsed = ln::parsePreset(readTextFile(presetPath));
    if (!parsed)
        throw std::runtime_error("Bad Lineage preset: " + presetPath.string());

    ln::Params params = parsed->params;
    ln::PrintBuffer printed;
    const ln::PrintBuffer* printPtr = nullptr;
    if (parsed->autoPrint || params[ln::ParamId::genMix] > 0.01f) {
        ln::Params bakeParams = params;
        for (int m = 0; m < ln::kMacroCount; ++m)
            bakeParams[ln::macroParam(m)] = 0.0f;
        printed = ln::Engine::renderPrint(bakeParams, parsed->routes, parsed->curves, kSr, bpm, parsed->printRoot);
        for (int s = 0; s < parsed->printStacks && printed.valid(); ++s)
            printed = ln::Engine::renderPrint(bakeParams, parsed->routes, parsed->curves, kSr, bpm, parsed->printRoot,
                                              &printed, true);
        printPtr = &printed;
    }

    ln::Engine engine;
    engine.prepare(kSr, kBlock, 4);
    engine.setModCurves(parsed->curves);
    engine.setRoutes(parsed->routes);
    if (printPtr != nullptr && printPtr->valid())
        engine.publishPrint(*printPtr);

    const double totalBeats = 4.0 * bars;
    const int totalFrames = static_cast<int>(std::llround((totalBeats * 60.0 / bpm) * kSr));
    const double beatsPerSample = bpm / 60.0 / kSr;

    std::vector<float> out(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::vector<float> bufL(kBlock), bufR(kBlock);
    int activeIdx = -1;

    for (int pos = 0; pos < totalFrames; pos += kBlock) {
        const int n = std::min(kBlock, totalFrames - pos);
        const double beat = static_cast<double>(pos) * beatsPerSample;
        const double prog = static_cast<double>(pos) / static_cast<double>(totalFrames);

        int found = -1;
        for (int idx = 0; idx < static_cast<int>(chords.size()); ++idx) {
            if (beat >= chords[idx].startBeat && beat < chords[idx].startBeat + chords[idx].durBeats) {
                found = idx;
                break;
            }
        }
        if (found != activeIdx) {
            if (activeIdx >= 0) {
                for (int note : chords[activeIdx].notes)
                    engine.noteOff(note);
            }
            if (found >= 0) {
                for (int note : chords[found].notes)
                    engine.noteOn(note, chords[found].vel);
            }
            activeIdx = found;
        }
        if (automate)
            automate(params, engine, prog);

        engine.process(params, {bpm, beat, true}, bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i) {
            out[static_cast<std::size_t>(pos + i) * 2u] = bufL[i];
            out[static_cast<std::size_t>(pos + i) * 2u + 1u] = bufR[i];
        }
    }
    return out;
}

// Lay a crisp stepper groove subtly under DnB bass clips with clean 3ms-attack kick ducking.
std::vector<float> withLineageDrums(std::vector<float> bass, BreakPattern pat, int bars, double drumMix = 0.36) {
    pat.withSub = false;
    pat.withDubStabs = false;
    const auto drums = renderBreakStem(pat, bars);
    const double samplesPerBeat = 60.0 / pat.bpm * kSr;
    std::vector<double> kicks;
    for (int bar = 0; bar < bars; ++bar)
        for (const auto& hit : pat.hits)
            if (hit.note == 36)
                kicks.push_back((4.0 * bar + hit.beat) * samplesPerBeat);
    const std::size_t frames = std::min(bass.size(), drums.size()) / 2u;
    for (std::size_t i = 0; i < frames; ++i) {
        double duck = 1.0;
        for (const double k : kicks) {
            const double dt = (static_cast<double>(i) - k) / kSr;
            if (dt >= 0.0 && dt < 0.22)
                duck = std::min(duck, 1.0 - 0.42 * std::min(1.0, dt / 0.003) * std::exp(-dt / 0.065));
        }
        for (std::size_t c = 0; c < 2u; ++c)
            bass[i * 2u + c] = static_cast<float>(bass[i * 2u + c] * duck + drums[i * 2u + c] * drumMix);
    }
    return bass;
}

} // namespace

// ============================================================================
// LINEAGE 2.0 (6 showcase clips: Gen-3 Strata, Poly 4 Strata, Granular Freeze,
//              Virus HyperSaw Chili, Bode Gen-3 Warp, and Halftime Strata Ghost)
// ============================================================================
void renderLineageClips(const fs::path& repoRoot, const fs::path& outDir) {
    const fs::path pDir = repoRoot / "products/lineage/presets";

    // 1. Obsidian Crown (Gen-3 Strata flagship, 172 BPM F minor over stepper drums)
    {
        const std::vector<NoteEvent> riff = {
            {0.00, 1.85, 29, 0.96f, 0.0f},  {2.00, 1.35, 32, 0.90f, 0.0f},   {3.50, 0.48, 31, 0.86f, 0.0f},
            {4.00, 1.85, 29, 0.96f, 0.0f},  {6.00, 1.25, 36, 0.92f, -2.0f},  {7.35, 0.62, 34, 0.88f, 0.0f},
            {8.00, 1.85, 29, 0.98f, 0.0f},  {10.00, 1.40, 39, 0.92f, -2.0f}, {11.50, 0.48, 36, 0.88f, 0.0f},
            {12.00, 1.85, 29, 0.98f, 0.0f}, {14.00, 0.95, 32, 0.90f, 0.0f},  {15.00, 0.95, 31, 0.92f, -2.0f},
        };
        auto audio = renderLineageMono(
            pDir / "01-strata-obsidian-crown.json", 172.0, 4, riff, [](ln::Params& p, ln::Engine&, double t) {
                p[ln::ParamId::macro1] = lerpF(0.0f, 0.42f, 0.5 - 0.5 * std::cos(kTwoPi * t));
                p[ln::ParamId::macro4] = lerpF(0.0f, 0.38f, smoothStep((t - 0.25) / 0.55));
                p[ln::ParamId::macro6] = lerpF(0.0f, 0.34f, 0.5 - 0.5 * std::cos(kTwoPi * 2.0 * t));
            });
        audio = withLineageDrums(std::move(audio), stepperBreak(172.0), 4, 0.34);
        emitClip(outDir, "lineage", "01-strata-obsidian-crown", "Obsidian Crown · Gen-3 Strata", "Gen-3 Strata", 172.0,
                 "F min",
                 "Flagship Gen-3 Re-Sculpted HyperSaw Strata layer played chromatically over a locked F1 sub with live "
                 "Open, Notch and Scrub macros",
                 std::move(audio), -13.0);
    }

    // 2. Poly Strata Choir (4-voice polyphonic chromatic Strata chords + lowest-note mono sub)
    {
        const std::vector<ChordEvent> prog = {
            {0.00, 3.90, {33, 40, 43, 47}, 0.88f},  // Am9
            {4.00, 3.90, {29, 36, 40, 43}, 0.88f},  // Fmaj9
            {8.00, 3.90, {31, 38, 41, 45}, 0.88f},  // Gm9
            {12.00, 3.90, {33, 40, 45, 48}, 0.90f}, // Am
        };
        auto audio = renderLineageChords(
            pDir / "05-strata-poly-cathedral.json", 172.0, 4, prog, [](ln::Params& p, ln::Engine&, double t) {
                p[ln::ParamId::macro1] = lerpF(0.05f, 0.55f, 0.5 - 0.5 * std::cos(kTwoPi * t));
                p[ln::ParamId::macro2] = lerpF(0.0f, 0.32f, smoothStep((t - 0.3) / 0.5));
            });
        emitClip(outDir, "lineage", "02-strata-poly-choir", "Poly Strata Choir", "Poly 4 Strata", 172.0, "A min",
                 "Four-voice polyphonic chromatic Hi-Strata chords gliding above an LR4 mono sub locked to each "
                 "chord’s lowest note",
                 std::move(audio), -13.6);
    }

    // 3. Glass Freeze & Scan (Virus Grain + Formant held in dual-Hann granular Freeze)
    {
        const std::vector<NoteEvent> riff = {
            {0.00, 2.85, 31, 0.94f, 0.0f},  {3.00, 0.95, 34, 0.88f, 0.0f}, {4.00, 2.85, 31, 0.94f, 0.0f},
            {7.00, 0.95, 38, 0.90f, -2.0f}, {8.00, 2.85, 34, 0.94f, 0.0f}, {11.00, 0.95, 36, 0.90f, 0.0f},
            {12.00, 3.85, 31, 0.96f, 0.0f},
        };
        auto audio = renderLineageMono(
            pDir / "04-strata-glass-freeze.json", 172.0, 4, riff, [](ln::Params& p, ln::Engine&, double t) {
                p[ln::ParamId::macro2] = lerpF(0.0f, 0.65f, 0.5 - 0.5 * std::cos(kTwoPi * t));
                p[ln::ParamId::macro1] = lerpF(0.0f, 0.45f, smoothStep((t - 0.2) / 0.6));
            });
        emitClip(outDir, "lineage", "03-strata-glass-freeze", "Glass Freeze · Virus Grain", "Granular Freeze", 172.0,
                 "G min",
                 "Virus Grain formant core captured in dual-Hann Strata Freeze, played chromatically while scanning "
                 "the frozen harmonic cloud",
                 std::move(audio), -13.4);
    }

    // 4. HyperSaw Chili Roller (Access Virus HyperSaw + Post-P1 + Chili ADAA2 over stepper break)
    {
        const std::vector<NoteEvent> roller = {
            {0.00, 1.45, 29, 0.98f, 0.0f},  {1.75, 0.70, 29, 0.86f, 0.0f},  {2.50, 0.95, 32, 0.92f, 0.0f},
            {3.50, 0.45, 31, 0.88f, 0.0f},  {4.00, 1.45, 29, 0.98f, 0.0f},  {5.75, 0.70, 36, 0.90f, 0.0f},
            {6.50, 0.95, 34, 0.92f, -2.0f}, {7.50, 0.45, 32, 0.86f, 0.0f},  {8.00, 1.45, 29, 0.98f, 0.0f},
            {9.75, 0.70, 39, 0.92f, 0.0f},  {10.50, 0.95, 37, 0.92f, 0.0f}, {11.50, 0.45, 36, 0.88f, 0.0f},
            {12.00, 1.45, 29, 0.98f, 0.0f}, {13.75, 0.70, 32, 0.90f, 0.0f}, {14.50, 1.40, 31, 0.94f, -2.0f},
        };
        auto audio = renderLineageMono(
            pDir / "28-virus-hypersaw-chili.json", 172.0, 4, roller, [](ln::Params& p, ln::Engine&, double t) {
                p[ln::ParamId::macro1] = lerpF(0.0f, 0.48f, 0.5 - 0.5 * std::cos(kTwoPi * t));
                p[ln::ParamId::macro2] = lerpF(0.0f, 0.42f, smoothStep((t - 0.35) / 0.45));
                p[ln::ParamId::macro4] = lerpF(0.0f, 0.36f, 0.5 - 0.5 * std::cos(kTwoPi * 2.0 * t));
            });
        audio = withLineageDrums(std::move(audio), stepperBreak(172.0), 4, 0.34);
        emitClip(outDir, "lineage", "04-virus-hypersaw-chili", "HyperSaw Chili · Post-P1", "Virus Spice", 172.0,
                 "F min",
                 "Seven-saw HyperSaw pushed through Post-Pole-1 diode-clipping ladder, Chili ADAA2 Spice and stereo "
                 "Dual Notch",
                 std::move(audio), -13.0);
    }

    // 5. Bode Strata Warp (Gen-3 TZFM + elliptic Hilbert Bode FreqShift + Bounce + Disperse)
    {
        const std::vector<NoteEvent> neuro = {
            {0.00, 2.75, 29, 0.96f, 0.0f},  {3.00, 0.92, 32, 0.88f, 0.0f}, {4.00, 1.85, 34, 0.92f, -2.0f},
            {6.00, 1.92, 29, 0.96f, 0.0f},  {8.00, 2.75, 29, 0.96f, 0.0f}, {11.00, 0.92, 36, 0.90f, 0.0f},
            {12.00, 3.85, 29, 0.96f, 0.0f},
        };
        auto audio = renderLineageMono(
            pDir / "11-strata-bode-warp.json", 172.0, 4, neuro, [](ln::Params& p, ln::Engine&, double t) {
                p[ln::ParamId::macro1] = lerpF(0.0f, 0.52f, 0.5 - 0.5 * std::cos(kTwoPi * t));
                p[ln::ParamId::macro2] = lerpF(0.0f, 0.44f, smoothStep((t - 0.25) / 0.55));
            });
        emitClip(outDir, "lineage", "05-bode-strata-warp", "Bode Strata Warp · Gen-3", "FreqShift Gen-3", 172.0,
                 "F min",
                 "Gen-3 TZFM Strata loop swept through elliptic Hilbert Bode frequency shifting, Bounce shaper and "
                 "6-stage allpass dispersion",
                 std::move(audio), -13.2);
    }

    // 6. Halftime Strata Ghost (140 BPM reversed Gen-3 TZFM + 12-pole Phaser over halftime drums)
    {
        const std::vector<NoteEvent> half = {
            {0.00, 3.85, 29, 0.94f, 0.0f}, {4.00, 2.75, 32, 0.90f, 0.0f},  {7.00, 0.95, 31, 0.86f, 0.0f},
            {8.00, 3.85, 29, 0.96f, 0.0f}, {12.00, 3.85, 28, 0.94f, 1.0f},
        };
        auto audio = renderLineageMono(
            pDir / "35-halftime-strata-ghost.json", 140.0, 4, half, [](ln::Params& p, ln::Engine&, double t) {
                p[ln::ParamId::macro1] = lerpF(0.0f, 0.45f, 0.5 - 0.5 * std::cos(kTwoPi * t));
                p[ln::ParamId::macro2] = lerpF(0.0f, 0.52f, smoothStep((t - 0.2) / 0.6));
            });
        audio = withLineageDrums(std::move(audio), halftimeBreak(140.0), 4, 0.30);
        emitClip(outDir, "lineage", "06-halftime-strata-ghost", "Halftime Strata Ghost", "Halftime", 140.0, "F min",
                 "Reversed Gen-3 Strata loop gliding through a 12-pole stereo Phaser at 140 BPM over a phase-locked "
                 "sub floor",
                 std::move(audio), -13.2);
    }
}

} // namespace hba::showcase
