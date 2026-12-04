// SPDX-License-Identifier: GPL-3.0-or-later
#include "dp/engine.h"
#include "dp/preset.h"
#include "showcase_common.h"
#include "tf/engine.h"
#include "tf/preset.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <vector>

namespace hba::showcase {

// ============================================================================
// DIPTYCH (6 clips: a factory preset each over a real source, its own macros doing the moving)
// ============================================================================
namespace {

// A note the engine hears (its Key source): on at `beat`, held for `beats`.
struct KeyNote {
    double beat;
    double beats;
    int note;
};

// `audio` through a Diptych preset on the grid: the engine's latency is taken off the front, so the clip stays in
// time with its source. `automate` sets parameters (the macros) by how far through the clip it is.
std::vector<float> processWithDiptych(const fs::path& presetPath, double bpm, std::vector<float> audio,
                                      const std::function<void(dp::Params&, double prog)>& automate,
                                      const std::vector<KeyNote>& keys = {}) {
    const auto parsed = dp::parsePreset(readTextFile(presetPath));
    if (!parsed)
        throw std::runtime_error("Bad Diptych preset: " + presetPath.string());
    dp::Params params = parsed->params;

    dp::Engine engine;
    const int factor = dp::kQualityFactors[static_cast<std::size_t>(params.choice(dp::ParamId::quality))];
    engine.prepare(kSr, kBlock, factor);
    engine.setRoutes(parsed->routes);
    engine.setModCurves(parsed->curves);
    const int latency = engine.latencySamples();

    const int clipFrames = static_cast<int>(audio.size() / 2);
    const int totalFrames = clipFrames + latency;
    const double beatsPerSample = bpm / 60.0 / kSr;
    std::vector<float> out(audio.size(), 0.0f);
    std::vector<float> bufL(kBlock), bufR(kBlock);

    for (int pos = 0; pos < totalFrames; pos += kBlock) {
        const int n = std::min(kBlock, totalFrames - pos);
        const double beat = static_cast<double>(pos) * beatsPerSample;
        const double nextBeat = static_cast<double>(pos + n) * beatsPerSample;
        if (automate)
            automate(params, std::min(1.0, static_cast<double>(pos) / static_cast<double>(clipFrames)));
        for (const KeyNote& k : keys) {
            if (k.beat >= beat && k.beat < nextBeat)
                engine.noteOn(k.note);
            if (k.beat + k.beats >= beat && k.beat + k.beats < nextBeat)
                engine.noteOff(k.note);
        }
        for (int i = 0; i < n; ++i) {
            const int at = pos + i;
            bufL[static_cast<std::size_t>(i)] = at < clipFrames ? audio[static_cast<std::size_t>(at) * 2u] : 0.0f;
            bufR[static_cast<std::size_t>(i)] = at < clipFrames ? audio[static_cast<std::size_t>(at) * 2u + 1u] : 0.0f;
        }
        engine.process(params, {bpm, beat, true}, bufL.data(), bufR.data(), n);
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

void setMacro(dp::Params& p, int number, float value) { p[dp::macroParam(number - 1)] = std::clamp(value, 0.0f, 1.0f); }

// 0 at the start, 1 in the middle, 0 at the end.
float arch(double t) { return static_cast<float>(std::sin(kTwoPi * 0.5 * std::clamp(t, 0.0, 1.0))); }

} // namespace

void renderDiptychClips(const fs::path& repoRoot, const fs::path& outDir) {
    const fs::path dpDir = repoRoot / "products/diptych/presets";
    const fs::path tfDir = repoRoot / "products/tract-form/presets";

    // 1. Slow Tide (held saw fifths -> LP 24 into a linked HP 12, its Motion sweeping; Climb opens over the clip)
    {
        const std::vector<NoteEvent> fifths = {
            {0.0, 7.6, 41, 0.92f, 0.0f},
            {8.0, 7.6, 37, 0.92f, 0.0f},
            {16.0, 7.6, 39, 0.92f, 0.0f},
            {24.0, 7.8, 36, 0.95f, 0.0f},
        };
        auto stem = renderHeldNotes(172.0, 8, fifths, {7, 12}, 9000.0, 0.18);
        auto wet = processWithDiptych(dpDir / "slow-tide.json", 172.0, std::move(stem), [](dp::Params& p, double t) {
            setMacro(p, 1, lerpF(0.0f, 0.8f, smoothStep(t))); // Climb
            setMacro(p, 2, 0.5f * arch(t));                   // Reso
        });
        emitClip(outDir, "diptych", "01-slow-tide-fifths", "Slow Tide", "Linked Sweep", 172.0, "F Minor",
                 "Long saw fifths through an LP 24 into a linked HP 12: Motion sweeps the pair together while Climb "
                 "opens them over eight bars",
                 std::move(wet), -13.0);
    }

    // 2. Jaw Talk (rolling Tract Form reese -> Vowel into a Ladder 6; Vowel and Chatter make it speak)
    {
        const std::vector<NoteEvent> roller = {
            {0.00, 0.70, 33, 0.94f, 0.0f},  {0.75, 0.70, 33, 0.88f, 0.0f},  {1.50, 0.90, 36, 0.95f, 0.0f},
            {2.50, 0.70, 35, 0.92f, 0.0f},  {3.25, 0.65, 33, 0.88f, 0.0f},  {4.00, 0.70, 33, 0.96f, 0.0f},
            {4.75, 0.70, 40, 0.94f, -2.0f}, {5.50, 0.90, 38, 0.92f, 0.0f},  {6.50, 1.35, 36, 0.94f, -3.0f},
            {8.00, 0.70, 33, 0.96f, 0.0f},  {8.75, 0.70, 33, 0.90f, 0.0f},  {9.50, 0.90, 41, 0.96f, -1.0f},
            {10.50, 0.70, 40, 0.92f, 0.0f}, {11.25, 0.65, 36, 0.88f, 0.0f}, {12.00, 1.40, 35, 0.95f, 0.0f},
            {13.50, 2.30, 33, 1.00f, 0.0f},
        };
        auto raw =
            renderTractSequence(tfDir / "coupled-reese.json", 170.0, 4, roller, [](tf::Params& p, tf::Engine&, double) {
                p[tf::ParamId::tract] = 0.0f;
                p[tf::ParamId::drive] = 0.22f;
            });
        auto wet = processWithDiptych(dpDir / "jaw-talk.json", 170.0, std::move(raw), [](dp::Params& p, double t) {
            setMacro(p, 1, static_cast<float>(0.5 + 0.45 * std::sin(kTwoPi * t * 2.0))); // Vowel
            setMacro(p, 3, lerpF(0.2f, 0.9f, t));                                        // Chatter
            setMacro(p, 2, 0.4f);                                                        // Focus
        });
        emitClip(outDir, "diptych", "02-jaw-talk-reese", "Jaw Talk", "Vowel", 170.0, "A Minor",
                 "A rolling reese through the Vowel filter into a Ladder 6: the Vowel macro walks it through its "
                 "mouths as Chatter brings the modulators in",
                 std::move(wet), -13.0);
    }

    // 3. Sixteenth Gate (film chords -> a tempo-locked LP 24 gate; Open and Depth build, Double halves the step)
    {
        const std::vector<std::array<int, 4>> chords = {
            {41, 56, 60, 63}, {37, 56, 61, 65}, {39, 58, 61, 67}, {36, 55, 60, 64},
            {41, 56, 60, 63}, {37, 56, 61, 65}, {39, 58, 61, 67}, {36, 55, 60, 64},
        };
        auto stem = renderChordStem(140.0, 8, chords, 7000.0, 0.2);
        auto wet =
            processWithDiptych(dpDir / "sixteenth-gate.json", 140.0, std::move(stem), [](dp::Params& p, double t) {
                setMacro(p, 1, lerpF(0.0f, 0.75f, smoothStep(t))); // Open
                setMacro(p, 3, lerpF(0.2f, 0.9f, t));              // Depth
                setMacro(p, 5, t > 0.75 ? 1.0f : 0.0f);            // Double, for the last two bars
            });
        emitClip(outDir, "diptych", "03-sixteenth-gate-chords", "Sixteenth Gate", "Rhythmic", 140.0, "F Minor",
                 "Held chords chopped by a Motion modulator on an LP 24 in sixteenths, opening and deepening, "
                 "doubling for the last two bars",
                 std::move(wet), -13.2);
    }

    // 4. Tuned Pipe (an Amen break -> a Comb+ that follows the played note: the break plays a bassline)
    {
        auto stem = renderBreakStem(amenBreak(172.0), 4);
        const std::vector<KeyNote> line = {
            {0.0, 1.9, 53}, {2.0, 0.9, 53},  {3.0, 0.9, 56},  {4.0, 1.9, 51},  {6.0, 0.9, 51},  {7.0, 0.9, 48},
            {8.0, 1.9, 53}, {10.0, 0.9, 60}, {11.0, 0.9, 58}, {12.0, 1.9, 56}, {14.0, 1.9, 55},
        };
        auto wet = processWithDiptych(
            dpDir / "tuned-pipe.json", 172.0, std::move(stem),
            [](dp::Params& p, double t) {
                setMacro(p, 2, lerpF(0.2f, 0.7f, t)); // Sustain
                setMacro(p, 1, 0.5f * arch(t));       // Bright
            },
            line);
        emitClip(outDir, "diptych", "04-tuned-pipe-break", "Tuned Pipe", "Key Tracking", 172.0, "F Minor",
                 "An Amen break through a comb that tracks MIDI notes: Key at +100% tunes the pipe, so the drums "
                 "play a bassline",
                 std::move(wet), -12.8);
    }

    // 5. Touch Acid (staccato acid bass -> a Ladder 24 opened by the envelope follower; Touch and Squelch rise)
    {
        const std::vector<NoteEvent> funk = {
            {0.00, 0.40, 36, 0.98f, 0.0f},  {0.75, 0.35, 48, 0.92f, 0.0f},  {1.50, 0.45, 39, 0.94f, 0.0f},
            {2.25, 0.40, 43, 0.96f, 0.0f},  {3.00, 0.40, 46, 0.95f, -3.0f}, {3.50, 0.35, 39, 0.88f, 0.0f},
            {4.00, 0.40, 36, 1.00f, 0.0f},  {4.75, 0.35, 51, 0.95f, 0.0f},  {5.50, 0.45, 48, 0.92f, 0.0f},
            {6.25, 0.40, 43, 0.94f, 0.0f},  {7.00, 0.75, 41, 0.96f, -2.0f}, {8.00, 0.40, 36, 0.98f, 0.0f},
            {8.75, 0.35, 48, 0.92f, 0.0f},  {9.50, 0.45, 46, 0.96f, 0.0f},  {10.25, 0.40, 43, 0.94f, 0.0f},
            {11.00, 0.75, 39, 0.95f, 0.0f}, {12.00, 0.40, 36, 1.00f, 0.0f}, {12.75, 0.35, 43, 0.94f, 0.0f},
            {13.50, 0.45, 41, 0.92f, 0.0f}, {14.25, 0.45, 39, 0.90f, 0.0f}, {15.00, 0.80, 36, 1.00f, 0.0f},
        };
        auto raw = renderTractSequence(tfDir / "acid-snap.json", 132.0, 4, funk,
                                       [](tf::Params& p, tf::Engine&, double) { p[tf::ParamId::drive] = 0.25f; });
        auto wet = processWithDiptych(dpDir / "touch-acid.json", 132.0, std::move(raw), [](dp::Params& p, double t) {
            setMacro(p, 3, lerpF(0.2f, 1.0f, t));  // Touch
            setMacro(p, 2, lerpF(0.0f, 0.6f, t));  // Squelch
            setMacro(p, 4, lerpF(0.0f, 0.45f, t)); // Drive
        });
        emitClip(outDir, "diptych", "05-touch-acid-bass", "Touch Acid", "Env Follower", 132.0, "C Minor",
                 "The envelope follower opens a saturating Ladder 24 on every note of a staccato bass, harder as "
                 "Touch and Squelch come up",
                 std::move(wet), -13.2);
    }

    // 6. Split Decks (a stepper break -> a Morph filter to each side; Trade swaps them, Apart spreads them)
    {
        auto stem = renderBreakStem(stepperBreak(172.0), 4);
        auto wet = processWithDiptych(dpDir / "split-decks.json", 172.0, std::move(stem), [](dp::Params& p, double t) {
            setMacro(p, 3, static_cast<float>(0.5 - 0.5 * std::cos(kTwoPi * t * 2.0))); // Morph
            setMacro(p, 5, lerpF(0.0f, 0.9f, smoothStep(t)));                           // Trade
            setMacro(p, 7, 0.6f * arch(t));                                             // Apart
        });
        emitClip(outDir, "diptych", "06-split-decks-break", "Split Decks", "Left/Right", 172.0, "F min",
                 "A stepper break with a Morph filter on each side, Left/Right: the two trade places and pull "
                 "apart across the stereo field",
                 std::move(wet), -12.8);
    }
}

} // namespace hba::showcase
