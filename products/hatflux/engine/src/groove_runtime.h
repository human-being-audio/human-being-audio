// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux's four-lane groove sequencer. What each step plays is `grooveStepPlay`; this plays it at its time to the
// sample. A step set early is met ahead of the song position, so it needs no latency.
#pragma once

#include "ss/groove.h"
#include "ss/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace ss::dsp {

struct GrooveTrigger {
    int lane = 0; // 0=HAT, 1=SHK, 2=CYM, 3=MET
    float vel = 0.85f;
    float open = 0.15f; // 0..1
    bool chokeOpen = false;
};

struct GrooveRuntime {
    static constexpr int kMaxPending = 64; // four lanes of the fastest steps, each late and struck four times

    struct Pending {
        bool used = false;
        int delaySamples = 0;
        GrooveTrigger trig{};
    };

    // A host that slows down inside a block starts the next one a little behind where this one ended.
    static constexpr double kBlockOverrunBeats = 1.0 / 16.0;
    // What rounding can leave between two positions that are the same, in steps.
    static constexpr double kPlaceEps = 1.0e-9;

    // Where the host says it goes back from and to, in quarters: nothing past `loopEnd` plays early, and the steps from
    // `loopStart` do so in its place. Equal, the song stops there. Both zero, the host didn't say.
    double loopStart = 0.0;
    double loopEnd = 0.0;

    double freePhaseSteps = 0.0;
    double lastBeats = 0.0;
    double lastStepQuarters = 0.0;
    std::array<int, kGrooveLanes> lastStepIdx{-1, -1, -1, -1};
    std::array<int, kGrooveLanes> activeDisplayStep{-1, -1, -1, -1};
    // The steps each lane has already played early: bit k is the k-th after the last one the song reached, or the k-th
    // of the loop it is about to go back to.
    std::array<std::uint32_t, kGrooveLanes> ahead{};
    std::array<std::uint32_t, kGrooveLanes> aheadOfLoop{};
    std::array<Pending, kMaxPending> queue{};
    int waiting = 0;
    bool wasRunning = false;

    void reset() noexcept HBA_NONBLOCKING {
        freePhaseSteps = 0.0;
        lastBeats = 0.0;
        lastStepQuarters = 0.0;
        for (int l = 0; l < kGrooveLanes; ++l) {
            lastStepIdx[static_cast<std::size_t>(l)] = -1;
            activeDisplayStep[static_cast<std::size_t>(l)] = -1;
            ahead[static_cast<std::size_t>(l)] = 0;
            aheadOfLoop[static_cast<std::size_t>(l)] = 0;
        }
        for (auto& q : queue)
            q.used = false;
        waiting = 0;
        wasRunning = false;
    }

    // `steps` counted from `by` steps further on.
    static constexpr std::uint32_t countedFrom(std::uint32_t steps, int by) noexcept HBA_NONBLOCKING {
        if (std::abs(by) >= 32)
            return 0;
        return by >= 0 ? steps >> by : steps << -by;
    }

    void enqueue(int delaySamples, GrooveTrigger trig) noexcept HBA_NONBLOCKING {
        const int d = std::max(0, delaySamples);
        for (auto& slot : queue) {
            if (!slot.used) {
                slot.used = true;
                slot.delaySamples = d;
                slot.trig = trig;
                ++waiting;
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

        // Before the steps, so a hit put off now waits its whole delay.
        if (waiting > 0)
            for (auto& slot : queue)
                if (slot.used && --slot.delaySamples <= 0) {
                    slot.used = false;
                    --waiting;
                    onTrigger(slot.trig);
                }

        const double safeFs = std::max(fs, 8000.0);
        const double safeBpm = std::clamp(bpm, kMinBpm, kMaxBpm);
        const double stepQuarters = kGrooveRateQuarters[static_cast<std::size_t>(std::clamp(rateIdx, 0, 5))];
        const double stepsPerSec = (safeBpm / 60.0) / stepQuarters;
        const double samplesPerStep = safeFs / std::max(0.1, stepsPerSec);

        double phaseSteps = 0.0;
        if (hostPlaying) {
            phaseSteps = samplePpq / stepQuarters;
            freePhaseSteps = std::max(phaseSteps, 0.0); // stopped in a count-in, Latch starts from the first step
        } else {
            phaseSteps = freePhaseSteps;
            freePhaseSteps += stepsPerSec / safeFs;
        }

        // Swing holds back the odd steps, so an even one lasts longer. Below 0 the host counts in, and nothing plays
        // but what the first steps play early.
        const double reachedPlace = phaseSteps + kPlaceEps;
        const int pair = 2 * static_cast<int>(std::floor(reachedPlace * 0.5));
        const int songStep = reachedPlace < grooveStepPlace(pair + 1, swing01) ? pair : pair + 1;

        const bool saysEnd = loopStart != 0.0 || loopEnd != 0.0;
        const bool hasEnd = hostPlaying && saysEnd && samplePpq < loopEnd;
        const double loopFrom = loopStart / stepQuarters;
        const double loopTo = loopEnd / stepQuarters;
        int loopStep = static_cast<int>(std::floor(loopFrom));
        while (grooveStepPlace(loopStep, swing01) < loopFrom - kPlaceEps)
            ++loopStep;

        const double beats = phaseSteps * stepQuarters;
        const bool newRate = stepQuarters != lastStepQuarters;
        if (beats < lastBeats - kBlockOverrunBeats || newRate) {
            // Back by whole steps, the lane goes on as if the song had not moved: a step it has played early for the
            // place it would have come to stands for the one there now.
            const double back = (lastBeats - beats) / stepQuarters;
            const int backSteps = static_cast<int>(std::llround(back));
            const bool whole = !newRate && std::abs(back - backSteps) * stepQuarters <= kBlockOverrunBeats;
            for (std::size_t lane = 0; lane < ahead.size(); ++lane) {
                const int wouldBeNext = lastStepIdx[lane] + 1 - backSteps;
                // A loop one step long comes back to the place of the step that has just played.
                if (songStep != lastStepIdx[lane] || (whole && backSteps > 0))
                    lastStepIdx[lane] = std::max(songStep, 0) - 1;
                const int next = lastStepIdx[lane] + 1;
                if (aheadOfLoop[lane] != 0 && !newRate)
                    ahead[lane] = countedFrom(aheadOfLoop[lane], next - loopStep);
                else
                    ahead[lane] = whole ? countedFrom(ahead[lane], next - wouldBeNext) : 0;
                aheadOfLoop[lane] = 0;
            }
        }
        lastBeats = beats;
        lastStepQuarters = stepQuarters;

        const double samplesPerMs = safeFs * 0.001;
        const double furthest = (kGrooveTimingMs + kGrooveHumanMs * human01) * samplesPerMs;
        for (int lane = 0; lane < kGrooveLanes; ++lane) {
            const auto ul = static_cast<std::size_t>(lane);
            const int len = std::clamp(laneLens[ul], 1, kGrooveSteps);
            const auto stepAt = [&](int step) noexcept HBA_NONBLOCKING -> const GrooveStep& {
                return pat.lanes[ul][static_cast<std::size_t>(((step % len) + len) % len)];
            };
            activeDisplayStep[ul] = songStep < 0 ? -1 : songStep % len;

            const auto strike = [&](const GrooveStep& st, const GrooveStepPlay& play,
                                    int delay) noexcept HBA_NONBLOCKING {
                const float open = st.openness();
                const bool choke = autoChoke && lane == 0 && open < kGrooveOpenHat;
                const double apart = samplesPerStep / std::max(1, play.hits);
                for (int r = 0; r < play.hits; ++r) {
                    const GrooveTrigger hit{lane, play.velocity[static_cast<std::size_t>(r)], open, choke};
                    const int wait = delay + static_cast<int>(std::llround(r * apart));
                    if (wait == 0)
                        onTrigger(hit);
                    else
                        enqueue(wait, hit);
                }
            };

            // The step the song has reached, unless it has played: More Swing can also move the song position back
            // under one that has. An early one still to play here is one the song started or landed on.
            if (const int reached = songStep - lastStepIdx[ul]; reached > 0) {
                const bool played = (countedFrom(ahead[ul], reached - 1) & 1u) != 0;
                ahead[ul] = countedFrom(ahead[ul], reached);
                lastStepIdx[ul] = songStep;
                if (!played) {
                    const auto play = grooveStepPlay(stepAt(songStep), lane, songStep, human01);
                    strike(stepAt(songStep), play,
                           std::max(0, static_cast<int>(std::llround(play.offsetMs * samplesPerMs))));
                }
            }

            // The ones still to come whose time is before their place.
            const auto meet = [&](std::uint32_t& done, int first, double from, double until) noexcept HBA_NONBLOCKING {
                for (int k = 0; k < 32; ++k) {
                    const double place = grooveStepPlace(first + k, swing01);
                    const double away = (place - from) * samplesPerStep;
                    if (away > furthest || place >= until - kPlaceEps)
                        return;
                    const auto& st = stepAt(first + k);
                    if ((done >> k & 1u) != 0 || st.timing >= kGrooveHumanMs * human01)
                        continue;
                    const auto play = grooveStepPlay(st, lane, first + k, human01);
                    if (away > std::round(-play.offsetMs * samplesPerMs) + kPlaceEps * samplesPerStep)
                        continue;
                    done |= 1u << k;
                    strike(st, play, 0);
                }
            };
            constexpr double kNever = std::numeric_limits<double>::infinity();
            meet(ahead[ul], lastStepIdx[ul] + 1, phaseSteps, hasEnd ? loopTo : kNever);
            if (hasEnd && loopStart < loopEnd)
                meet(aheadOfLoop[ul], loopStep, loopFrom - (loopTo - phaseSteps), loopTo);
            else
                aheadOfLoop[ul] = 0;
        }
    }
};

} // namespace ss::dsp
