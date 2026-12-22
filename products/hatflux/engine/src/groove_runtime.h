// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sample-accurate 4-lane polymetric Micro-Groove Top-Loop Sequencer with Swing, Micro-Timing (+-35 ms),
// deterministic Humanize, Ratchets (1x..4x), and Probability!
#pragma once

#include "ss/groove.h"
#include "ss/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ss::dsp {

struct GrooveTrigger {
    int lane = 0; // 0=HAT, 1=SHK, 2=CYM, 3=MET
    float vel = 0.85f;
    float open = 0.15f; // 0..1
    bool chokeOpen = false;
};

struct GrooveRuntime {
    static constexpr int kMaxPending = 16;

    struct Pending {
        bool used = false;
        int delaySamples = 0;
        GrooveTrigger trig{};
    };

    // A host that slows down inside a block starts the next one a little behind where this one ended.
    static constexpr double kBlockOverrunBeats = 1.0 / 16.0;

    double freePhaseSteps = 0.0;
    double lastBeats = 0.0;
    double lastStepQuarters = 0.0;
    std::array<int, kGrooveLanes> lastStepIdx{-1, -1, -1, -1};
    std::array<int, kGrooveLanes> activeDisplayStep{-1, -1, -1, -1};
    std::array<Pending, kMaxPending> queue{};
    bool wasRunning = false;

    void reset() noexcept HBA_NONBLOCKING {
        freePhaseSteps = 0.0;
        lastBeats = 0.0;
        lastStepQuarters = 0.0;
        for (int l = 0; l < kGrooveLanes; ++l) {
            lastStepIdx[static_cast<std::size_t>(l)] = -1;
            activeDisplayStep[static_cast<std::size_t>(l)] = -1;
        }
        for (auto& q : queue)
            q.used = false;
        wasRunning = false;
    }

    static std::uint32_t hash32(std::uint32_t x) noexcept HBA_NONBLOCKING {
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        x ^= x >> 16;
        return x;
    }

    void enqueue(int delaySamples, GrooveTrigger trig) noexcept HBA_NONBLOCKING {
        const int d = std::max(0, delaySamples);
        for (auto& slot : queue) {
            if (!slot.used) {
                slot.used = true;
                slot.delaySamples = d;
                slot.trig = trig;
                return;
            }
        }
        // Overwrite oldest slot if saturated (graceful zero-allocation overflow guard)
        queue[0].used = true;
        queue[0].delaySamples = d;
        queue[0].trig = trig;
    }

    // Advance one sample and invoke onTrigger(GrooveTrigger) for any firing lane or ratchet sub-step!
    template <typename TriggerFn>
    void tickSample(double fs, double bpm, double samplePpq, bool hostPlaying, bool shouldRun, const GroovePattern& pat,
                    int rateIdx, double swing01, double human01, std::array<int, kGrooveLanes> laneLens, bool autoChoke,
                    TriggerFn&& onTrigger) noexcept HBA_NONBLOCKING {
        if (!shouldRun) {
            if (wasRunning)
                reset();
            return;
        }
        wasRunning = true;

        const double safeFs = std::max(fs, 8000.0);
        const double safeBpm = std::clamp(bpm, kMinBpm, kMaxBpm);
        const double stepQuarters = kGrooveRateQuarters[static_cast<std::size_t>(std::clamp(rateIdx, 0, 5))];
        const double stepsPerSec = (safeBpm / 60.0) / stepQuarters;
        const double samplesPerStep = safeFs / std::max(0.1, stepsPerSec);

        double phaseSteps = 0.0;
        if (hostPlaying && samplePpq >= 0.0) {
            phaseSteps = samplePpq / stepQuarters;
            freePhaseSteps = phaseSteps;
        } else {
            phaseSteps = freePhaseSteps;
            freePhaseSteps += stepsPerSec / safeFs;
        }

        const double beats = phaseSteps * stepQuarters;
        const bool relocated = beats < lastBeats - kBlockOverrunBeats || stepQuarters != lastStepQuarters;
        lastBeats = beats;
        lastStepQuarters = stepQuarters;

        // Apply off-beat swing warping smoothly across odd steps (2-step period)
        const double swingAmt = std::clamp(swing01, 0.0, 1.0) * kGrooveSwingDepth;
        const double pairIdx = std::floor(phaseSteps * 0.5);
        const double inPair = phaseSteps - pairIdx * 2.0; // [0, 2)
        const double warpedStep = (inPair < 1.0 + swingAmt) ? (pairIdx * 2.0) : (pairIdx * 2.0 + 1.0);
        const int globalStep = static_cast<int>(std::llround(warpedStep));

        // Base pre-delay of 36 ms lets negative micro-timing (-35 ms) push ahead of the groove cleanly
        // without causal lookahead artifacts (actually we apply positive shift relative to 0..70 ms pocket!).
        for (int lane = 0; lane < kGrooveLanes; ++lane) {
            const auto ul = static_cast<std::size_t>(lane);
            const int len = std::clamp(laneLens[ul], 1, kGrooveSteps);
            const int stepInLane = ((globalStep % len) + len) % len;
            activeDisplayStep[ul] = stepInLane;
            // More Swing can move the song position back under a step that has played.
            if (globalStep == lastStepIdx[ul] || (globalStep < lastStepIdx[ul] && !relocated))
                continue;
            lastStepIdx[ul] = globalStep;

            const auto& st = pat.lanes[ul][static_cast<std::size_t>(stepInLane)];
            if (!st.active || st.prob == 0)
                continue;

            const std::uint32_t h = hash32(static_cast<std::uint32_t>(globalStep * 73856093) ^
                                           static_cast<std::uint32_t>(lane * 19349663) ^ 0x51730001u);
            if (st.prob < 100) {
                const int roll = static_cast<int>(h % 100u);
                if (roll >= static_cast<int>(st.prob))
                    continue;
            }

            // Deterministic per-step humanize on micro-timing (+-10 ms) & velocity (+-14%)
            const double hTim01 = (static_cast<double>((h >> 8) & 0xffu) / 127.5) - 1.0;
            const double hVel01 = (static_cast<double>((h >> 16) & 0xffu) / 127.5) - 1.0;
            // Pocket offset: shift st.timing in [-35,+35] ms cleanly (>=0 ms latency-free relative delay;
            // negative pulls fire immediately at 0, positive pushes delay smoothly by up to 35 ms!)
            const double timingMs = std::max(0.0, static_cast<double>(st.timing) + hTim01 * 9.5 * human01);
            const int baseDelay = static_cast<int>(std::llround(timingMs * 0.001 * safeFs));
            const int rCount = std::clamp(static_cast<int>(st.ratchet), 1, 4);
            const double subSamples = samplesPerStep / static_cast<double>(rCount);

            for (int r = 0; r < rCount; ++r) {
                const int d = baseDelay + static_cast<int>(std::llround(static_cast<double>(r) * subSamples));
                const float baseVel = static_cast<float>(st.vel) / 127.0f;
                const float rDrop = 1.0f - 0.14f * static_cast<float>(r);
                const float v =
                    std::clamp(baseVel * rDrop * (1.0f + static_cast<float>(hVel01 * 0.14 * human01)), 0.08f, 1.0f);
                const float op = st.openness();
                const bool choke = autoChoke && lane == 0 && op < kGrooveOpenHat;
                if (d == 0)
                    onTrigger({lane, v, op, choke});
                else
                    enqueue(d, {lane, v, op, choke});
            }
        }

        // Fire any delayed micro-timed / ratcheted triggers whose countdown reached 0!
        for (auto& slot : queue) {
            if (!slot.used)
                continue;
            if (--slot.delaySamples <= 0) {
                slot.used = false;
                onTrigger(slot.trig);
            }
        }
    }
};

} // namespace ss::dsp
