// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tg/export.h"

#include "tg/engine.h"

#include <hba/core/smf.h>
#include <hba/core/wav.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace tg {

namespace {
// The bounce's note starts one bar before the loop it records (the pre-roll that settles the spiral, the filters and
// the smoothers), so the note's own clock reads this many quarters at the loop's first sample.
constexpr double kPreRollBeats = 4.0;
} // namespace

std::vector<float> renderOfflineLoop(const RenderRequest& request, const RenderCancelFn& cancelled) {
    const auto stop = [&cancelled] { return cancelled && cancelled(); };
    const double sr = request.sampleRate > 8000.0 ? request.sampleRate : 48000.0;
    const double bpm = std::clamp(request.bpm, kMinBpm, kMaxBpm);
    const double loopBeats = manifold::loopBeats(request.params);
    const double secondsPerBeat = 60.0 / bpm;

    const int loopSamples = std::max(256, static_cast<int>(std::llround(loopBeats * secondsPerBeat * sr)));
    const int warmupSamples =
        std::max(256, static_cast<int>(std::llround(kPreRollBeats * secondsPerBeat * sr))); // 1 bar pre-warm

    constexpr int kBlock = 256;
    auto engine = std::make_unique<Engine>();
    engine->prepare(sr, kBlock, request.oversampling);
    engine->setModCurves(request.curves);
    engine->setRoutes(request.routes);
    engine->setSceneMatrix(request.matrix);
    engine->noteOn(std::clamp(request.note, 12, 96), kShownVelocity);

    const int latency = std::max(0, engine->latencySamples());
    std::vector<float> bufL(kBlock, 0.0f);
    std::vector<float> bufR(kBlock, 0.0f);

    // Pre-warm from ppq = -4.0 up to 0.0 + latency pre-roll so recorded sample 0 lands on exact bar 1.1!
    const int totalWarmup = warmupSamples + latency;
    int done = 0;
    while (done < totalWarmup) {
        if (stop())
            return {};
        const int n = std::min(kBlock, totalWarmup - done);
        const double ppq = -kPreRollBeats + (static_cast<double>(done) / sr) / secondsPerBeat;
        Transport t{bpm, ppq, true};
        engine->process(request.params, t, bufL.data(), bufR.data(), n, nullptr);
        done += n;
    }

    // Record exact bar-locked loop [0 .. loopBeats) (shifted forward by latency so delayed output is aligned)
    std::vector<float> interleaved(static_cast<std::size_t>(loopSamples) * 2u, 0.0f);
    done = 0;
    while (done < loopSamples) {
        if (stop())
            return {};
        const int n = std::min(kBlock, loopSamples - done);
        const double ppq = (static_cast<double>(done + latency) / sr) / secondsPerBeat;
        Transport t{bpm, ppq, true};
        engine->process(request.params, t, bufL.data(), bufR.data(), n, nullptr);
        for (int i = 0; i < n; ++i) {
            const auto idx = static_cast<std::size_t>(done + i) * 2u;
            interleaved[idx] = bufL[static_cast<std::size_t>(i)];
            interleaved[idx + 1] = bufR[static_cast<std::size_t>(i)];
        }
        done += n;
    }
    return interleaved;
}

bool writeWavFloat(const std::string& path, const std::vector<float>& interleavedStereo, int sampleRate) {
    return hba::core::writeWavFloat(path, interleavedStereo, 2, sampleRate);
}

std::vector<std::uint8_t> exportMpeSmf(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                       const SceneMatrix& matrix, int rootNote, double bpm, double sampleRate) {
    constexpr std::uint16_t kPpq = 960;
    const double safeBpm = std::clamp(bpm, kMinBpm, kMaxBpm);
    const double loopBeats = manifold::loopBeats(params);
    const std::uint32_t totalTicks = static_cast<std::uint32_t>(std::llround(loopBeats * kPpq));
    const auto mode = manifold::modeOf(params);
    const int rangeSt = static_cast<int>(kMpeRanges[static_cast<std::size_t>(params.choice(ParamId::mpeRange))]);
    const double phaseOffset = std::clamp(static_cast<double>(params[ParamId::phaseOffset]), 0.0, 1.0);
    const double root = static_cast<double>(rootNote);
    std::array<hba::core::SmfTrack, kVoiceCount + 1> tracks;
    tracks[0].name = "MPE setup";
    for (int v = 0; v < kVoiceCount; ++v)
        tracks[static_cast<std::size_t>(v + 1)].name = "Voice " + std::to_string(v + 1);

    int seqOrder = 0;
    const auto addMsg = [&](std::uint32_t tick, std::uint8_t b0, std::uint8_t b1, std::uint8_t b2,
                            std::uint8_t sz = 3) {
        tracks[b0 & 0x0fu].events.push_back(hba::core::SmfEvent::msg(tick, seqOrder++, b0, b1, b2, sz));
    };

    // MPE Lower Zone MCM + per-channel RPN 00 00 at tick 0
    addMsg(0, 0xB0, 101, 0);
    addMsg(0, 0xB0, 100, 6);
    addMsg(0, 0xB0, 6, static_cast<std::uint8_t>(kVoiceCount));
    for (int v = 0; v < kVoiceCount; ++v) {
        const auto ch = static_cast<std::uint8_t>(v + 1);
        addMsg(0, static_cast<std::uint8_t>(0xB0 | ch), 101, 0);
        addMsg(0, static_cast<std::uint8_t>(0xB0 | ch), 100, 0);
        addMsg(0, static_cast<std::uint8_t>(0xB0 | ch), 6, static_cast<std::uint8_t>(rangeSt));
        addMsg(0, static_cast<std::uint8_t>(0xB0 | ch), 38, 0);
    }

    // Pitches as Engine::process sets them at its control ticks. The modulators step as the engine steps them: every
    // kControlInterval samples from the start of the bounce's pre-roll, each tick reading the modulators' sends of the
    // tick before (a modulator routed to its own or another's settings feeds back one tick late, as in the engine).
    // A point between ticks plays what the last tick set.
    const double sr = sampleRate > 8000.0 ? sampleRate : 48000.0;
    const double tickBeats = static_cast<double>(Engine::kControlInterval) / sr * safeBpm / 60.0;
    hba::core::ModPlayback<Motion> modPlayback{};
    ModSourceValues lastSends{};
    ModSourceValues tickSources{};
    long long ticksRun = 0; // control ticks run so far, from the pre-roll's start
    const auto sourcesAt = [&](double noteBeats) {
        const double beats = noteBeats - kPreRollBeats;
        const double seconds = noteBeats * 60.0 / safeBpm;
        // The note as the WAV bounce plays it: the first note a fresh engine hears, at the shown velocity, with the
        // Random level that note draws.
        ModSourceValues src = restingSources(params, kShownVelocity, rootNote);
        src[static_cast<std::size_t>(ModSource::random)] = noteRandomLevel(1);
        src[static_cast<std::size_t>(ModSource::ampEnv)] =
            manifold::envelopeAt(seconds, static_cast<double>(params[ParamId::attackMs]),
                                 static_cast<double>(params[ParamId::releaseMs]), 1.0e9);
        for (int m = 0; m < kModCount; ++m)
            src[static_cast<std::size_t>(modulatorSource(m))] = lastSends[static_cast<std::size_t>(modulatorSource(m))];
        const hba::dsp::LaneClock clock{beats, noteBeats, seconds, seconds, -1.0, 1};
        runModulators(params, routes, curves, clock, src, modPlayback);
        return src;
    };
    // Runs every control tick up to `noteBeats` (beats since the note, the pre-roll included).
    const auto stepTo = [&](double noteBeats) {
        while (ticksRun == 0 || static_cast<double>(ticksRun) * tickBeats <= noteBeats + 1.0e-12) {
            tickSources = sourcesAt(static_cast<double>(ticksRun) * tickBeats);
            lastSends = tickSources;
            ++ticksRun;
        }
    };
    const auto samplePitchesAt = [&](double beats) {
        stepTo(beats + kPreRollBeats);
        const ModSourceValues& src = tickSources;
        Params played = applySumsUnclamped(params, modSums(routes, src));
        const double morphBeforeClamp = static_cast<double>(played[ParamId::morph]);
        clampDestinations(played);
        if (mode == Mode::mobius)
            played[ParamId::morph] = static_cast<float>(mobiusMorph(params, routes, src, morphBeforeClamp));
        const auto at = manifold::positionAt(played, root, beats / loopBeats + phaseOffset);
        if (mode == Mode::spiral)
            return manifold::spiralVoicePitches(played, root, at.spiralPos);
        const MorphEval eval = manifold::chordPitches(played, matrix, root, at.morph);
        std::array<double, kVoiceCount> p{};
        const double cycleShift = mode == Mode::mobius ? 12.0 * static_cast<double>(at.mobiusCycle) : 0.0;
        for (int v = 0; v < kVoiceCount; ++v)
            p[static_cast<std::size_t>(v)] = eval.pitches[static_cast<std::size_t>(v)] + cycleShift;
        return p;
    };

    const auto startPitches = samplePitchesAt(0.0);
    std::array<int, kVoiceCount> baseNotes{};
    std::array<int, kVoiceCount> lastBends{};
    for (int v = 0; v < kVoiceCount; ++v) {
        const auto vi = static_cast<std::size_t>(v);
        const auto ch = static_cast<std::uint8_t>(v + 1);
        baseNotes[vi] = std::clamp(static_cast<int>(std::lround(startPitches[vi])), 12, 116);
        lastBends[vi] = 8192;
        addMsg(0, static_cast<std::uint8_t>(0xE0 | ch), 0, 64);
        addMsg(0, static_cast<std::uint8_t>(0x90 | ch), static_cast<std::uint8_t>(baseNotes[vi]), 110);
    }

    // Sample smooth 14-bit pitch-bend trajectories every 1/64th note (60 ticks at 960 PPQ)
    constexpr std::uint32_t kStepTicks = 60;
    for (std::uint32_t tick = kStepTicks; tick < totalTicks; tick += kStepTicks) {
        const auto pitches = samplePitchesAt(static_cast<double>(tick) / kPpq);
        for (int v = 0; v < kVoiceCount; ++v) {
            const auto vi = static_cast<std::size_t>(v);
            const auto ch = static_cast<std::uint8_t>(v + 1);
            const double bendSt = std::clamp(pitches[vi] - static_cast<double>(baseNotes[vi]),
                                             -static_cast<double>(rangeSt), static_cast<double>(rangeSt));
            const int bend14 =
                std::clamp(static_cast<int>(std::lround(8192.0 + (bendSt / rangeSt) * 8191.0)), 0, 16383);
            if (std::abs(bend14 - lastBends[vi]) >= 4) {
                addMsg(tick, static_cast<std::uint8_t>(0xE0 | ch), static_cast<std::uint8_t>(bend14 & 0x7F),
                       static_cast<std::uint8_t>((bend14 >> 7) & 0x7F));
                lastBends[vi] = bend14;
            }
        }
    }

    // Note-Offs just before loop end so DAW clips loop cleanly
    const std::uint32_t offTick = totalTicks > 10 ? totalTicks - 4 : totalTicks;
    for (int v = 0; v < kVoiceCount; ++v) {
        const auto ch = static_cast<std::uint8_t>(v + 1);
        addMsg(offTick, static_cast<std::uint8_t>(0x80 | ch),
               static_cast<std::uint8_t>(baseNotes[static_cast<std::size_t>(v)]), 0);
    }

    return hba::core::encodeSmf(std::move(tracks), kPpq, safeBpm, totalTicks);
}

} // namespace tg
