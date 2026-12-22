// SPDX-License-Identifier: GPL-3.0-or-later
#include "rm/engine.h"
#include "rm/preset.h"
#include "showcase_common.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace hba::showcase {

namespace {

// An echo is heard after its source, so every clip's source stops before the end and the repeats ring out alone.
std::vector<float> withTail(std::vector<float> audio, double bpm, double tailBars) {
    const auto fade = static_cast<std::size_t>(0.08 * kSr);
    const std::size_t frames = audio.size() / 2u;
    for (std::size_t i = 0; i < std::min(fade, frames); ++i) {
        const auto g = static_cast<float>(static_cast<double>(i) / static_cast<double>(fade));
        audio[(frames - 1u - i) * 2u] *= g;
        audio[(frames - 1u - i) * 2u + 1u] *= g;
    }
    audio.resize(audio.size() + 2u * static_cast<std::size_t>(std::llround(tailBars * 4.0 * 60.0 / bpm * kSr)), 0.0f);
    return audio;
}

// A dub mix drops the source out after a throw, so the thrown hit's repeats are heard alone in the gap.
std::vector<float> withDropouts(std::vector<float> audio, double bpm,
                                const std::vector<std::pair<double, double>>& spans) {
    const double samplesPerBeat = 60.0 / bpm * kSr;
    const double edge = 0.005 * kSr;
    const std::size_t frames = audio.size() / 2u;
    for (std::size_t i = 0; i < frames; ++i) {
        double g = 1.0;
        for (const auto& [b0, b1] : spans) {
            const double t = static_cast<double>(i), a = b0 * samplesPerBeat, b = b1 * samplesPerBeat;
            if (t > a - edge && t < b + edge)
                g = std::min(g, std::clamp(std::max((a - t) / edge, (t - b) / edge), 0.0, 1.0));
        }
        audio[i * 2u] *= static_cast<float>(g);
        audio[i * 2u + 1u] *= static_cast<float>(g);
    }
    return audio;
}

// `audio` through a Sendust preset on the grid, the transport playing so the synced heads lock to it: the engine's
// latency is taken off the front, so the clip stays in time with its source. `automate` sets parameters (the pads
// among them) by the beat. The last quarter second fades, so a tail still ringing never ends on a cut.
std::vector<float> processWithSendust(const fs::path& presetPath, double bpm, std::vector<float> audio,
                                      const std::function<void(rm::Params&, double beat)>& automate) {
    const auto parsed = rm::parsePreset(readTextFile(presetPath));
    if (!parsed)
        throw std::runtime_error("Bad Sendust preset: " + presetPath.string());

    rm::Engine engine;
    engine.prepare(kSr, kBlock);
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
        rm::Params params = parsed->params;
        if (automate)
            automate(params, beat);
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
    const int fade = std::min(clipFrames, static_cast<int>(0.25 * kSr));
    for (int i = 0; i < fade; ++i) {
        const auto g = static_cast<float>(static_cast<double>(i) / static_cast<double>(fade));
        out[static_cast<std::size_t>(clipFrames - 1 - i) * 2u] *= g;
        out[static_cast<std::size_t>(clipFrames - 1 - i) * 2u + 1u] *= g;
    }
    return out;
}

// From `from` at beat b0 to `to` at beat b1, eased.
float ramp(double beat, double b0, double b1, float from, float to) {
    return lerpF(from, to, smoothStep((beat - b0) / (b1 - b0)));
}

// Stabs and plucks stop short, so the gaps the repeats fill are quiet.
constexpr double kStabAttack = 0.003;
constexpr double kStabRelease = 0.1;

// A pad held over [b0, b1) beats.
float held(double beat, double b0, double b1) { return beat >= b0 && beat < b1 ? 1.0f : 0.0f; }

} // namespace

void renderSendustClips(const fs::path& repoRoot, const fs::path& outDir) {
    const fs::path rmDir = repoRoot / "products/sendust/presets";

    {
        // Minor-seventh stabs, mostly on offbeats and sparse enough that the repeats fill the space between them.
        const std::vector<NoteEvent> stabs = {
            {0.5, 0.3, 53, 0.86f},  {5.5, 0.3, 48, 0.84f},  {7.0, 0.3, 48, 0.72f},  {9.5, 0.3, 46, 0.86f},
            {13.5, 0.3, 53, 0.86f}, {15.0, 0.3, 53, 0.70f}, {17.5, 0.3, 48, 0.84f}, {21.5, 0.3, 46, 0.86f},
        };
        auto stem =
            withTail(renderHeldNotes(140.0, 6, stabs, {3, 7, 10}, 3200.0, 0.1, kStabAttack, kStabRelease), 140.0, 2.0);
        auto wet = processWithSendust(rmDir / "spring-dub-chamber.json", 140.0, std::move(stem),
                                      [](rm::Params& p, double beat) {
                                          p[rm::ParamId::feedback] = beat < 16.0 ? ramp(beat, 6.0, 14.0, 0.66f, 1.04f)
                                                                                 : ramp(beat, 18.0, 24.0, 1.04f, 0.55f);
                                      });
        emitClip(outDir, "sendust", "01-spring-dub-chamber-stabs", "Spring Dub Chamber", "Dub Feedback", 140.0,
                 "F Minor",
                 "Sparse minor-seventh stabs into a tape loop with a spring on its repeats: Feedback rises past "
                 "100 % and the repeats build on themselves, then it falls back and the tail rings out",
                 std::move(wet), -13.6);
    }

    {
        auto stem = withTail(withDropouts(renderBreakStem(stepperBreak(172.0), 6), 172.0, {{8.0, 10.0}, {16.0, 18.0}}),
                             172.0, 2.0);
        auto wet = processWithSendust(
            rmDir / "spring-kick-throw.json", 172.0, std::move(stem), [](rm::Params& p, double beat) {
                p[rm::ParamId::dubThrow] = held(beat, 7.0, 8.0) + held(beat, 15.0, 16.0) + held(beat, 23.0, 24.0);
                p[rm::ParamId::kick] = held(beat, 8.0, 8.5) + held(beat, 16.0, 16.5);
            });
        emitClip(outDir, "sendust", "02-spring-kick-throw-break", "Spring Kick Throw", "Throw & Kick", 172.0, "F Minor",
                 "A stepper break into a ping-pong dotted-eighth echo: Throw pushes the last beat of every other bar "
                 "into the loop, the break drops out, and Kick knocks the spring in the gap",
                 std::move(wet), -13.0);
    }

    {
        const std::vector<NoteEvent> lead = {
            {0.0, 1.4, 72, 0.9f},  {1.5, 0.45, 70, 0.8f},  {2.0, 0.9, 68, 0.85f},  {3.0, 0.9, 67, 0.8f},
            {4.0, 2.4, 65, 0.9f},  {8.0, 1.4, 72, 0.9f},   {9.5, 0.45, 75, 0.8f},  {10.0, 1.9, 77, 0.9f},
            {16.0, 1.4, 75, 0.9f}, {17.5, 0.45, 72, 0.8f}, {18.0, 0.9, 70, 0.85f}, {19.0, 0.9, 68, 0.8f},
            {20.0, 2.9, 65, 0.9f},
        };
        auto stem = withTail(renderHeldNotes(172.0, 6, lead, {12}, 4200.0, 0.12), 172.0, 1.25);
        auto wet =
            processWithSendust(rmDir / "motor-dive-echo.json", 172.0, std::move(stem), [](rm::Params& p, double beat) {
                p[rm::ParamId::brake] = held(beat, 12.0, 14.0) + held(beat, 23.0, 25.0);
            });
        emitClip(outDir, "sendust", "03-motor-dive-echo-lead", "Motor Dive Echo", "Tape Brake", 172.0, "F Minor",
                 "A saw lead into a ping-pong tape echo: Brake spins the motor down for two beats in bar 4 and "
                 "again as the lead ends, dragging the repeats' pitch down before the motor spins back up",
                 std::move(wet), -13.2);
    }

    {
        const std::vector<std::array<int, 4>> chords = {
            {41, 56, 60, 63}, {37, 56, 61, 65}, {39, 58, 61, 67}, {36, 55, 60, 64}, {41, 56, 60, 63}, {37, 56, 61, 65},
        };
        auto stem = withTail(renderChordStem(172.0, 6, chords, 5200.0, 0.16), 172.0, 2.0);
        auto wet = processWithSendust(
            rmDir / "reverse-spring-swell.json", 172.0, std::move(stem),
            [](rm::Params& p, double beat) { p[rm::ParamId::spring] = ramp(beat, 4.0, 16.0, 0.5f, 0.95f); });
        emitClip(outDir, "sendust", "04-reverse-spring-swell-chords", "Reverse Spring Swell", "Reverse Heads", 172.0,
                 "F Minor",
                 "Held chords through heads that play the tape backwards, so every repeat swells in, while Spring "
                 "rises from 50 % to 95 %",
                 std::move(wet), -13.4);
    }

    {
        const std::vector<NoteEvent> plucks = {
            {0.0, 0.25, 65, 0.9f},  {1.5, 0.25, 68, 0.8f},  {6.0, 0.25, 63, 0.85f},
            {8.0, 0.25, 65, 0.9f},  {9.5, 0.25, 72, 0.8f},  {14.0, 0.25, 70, 0.85f},
            {16.0, 0.25, 65, 0.9f}, {17.5, 0.25, 68, 0.8f}, {22.0, 0.25, 60, 0.85f},
        };
        auto stem =
            withTail(renderHeldNotes(172.0, 6, plucks, {12}, 6000.0, 0.1, kStabAttack, kStabRelease), 172.0, 2.0);
        auto wet =
            processWithSendust(rmDir / "fifth-ladder.json", 172.0, std::move(stem), [](rm::Params& p, double beat) {
                p[rm::ParamId::feedback] = ramp(beat, 4.0, 16.0, 0.62f, 0.8f);
            });
        emitClip(outDir, "sendust", "05-fifth-ladder-plucks", "Fifth Ladder", "Loop Shift", 172.0, "F Minor",
                 "Sparse plucks into a loop that pitches every pass up a fifth, so each repeat climbs above the last, "
                 "and more of them survive as Feedback rises from 62 % to 80 %",
                 std::move(wet), -13.4);
    }

    {
        // Short stabs three beats apart, so the hall the repeats smear into is heard between them.
        const std::vector<NoteEvent> stabs = {
            {0.0, 0.25, 53, 0.9f},  {3.0, 0.25, 48, 0.85f},  {6.0, 0.25, 46, 0.85f},
            {8.0, 0.25, 53, 0.9f},  {11.0, 0.25, 58, 0.85f}, {14.0, 0.25, 48, 0.85f},
            {16.0, 0.25, 53, 0.9f}, {19.0, 0.25, 46, 0.85f}, {22.0, 0.25, 48, 0.85f},
        };
        auto stem =
            withTail(renderHeldNotes(172.0, 6, stabs, {7, 15}, 5200.0, 0.1, kStabAttack, kStabRelease), 172.0, 1.0);
        auto wet =
            processWithSendust(rmDir / "tape-hall-smear.json", 172.0, std::move(stem), [](rm::Params& p, double beat) {
                p[rm::ParamId::smear] = ramp(beat, 0.0, 20.0, 0.3f, 0.95f);
            });
        emitClip(outDir, "sendust", "06-tape-hall-smear-stabs", "Tape Hall Smear", "Smear", 172.0, "F Minor",
                 "Short stabs into four heads on golden-ratio times, all feeding back across both sides: Smear "
                 "rises from 30 % to 95 % and blurs every repeat further toward a hall",
                 std::move(wet), -12.8);
    }
}

} // namespace hba::showcase
