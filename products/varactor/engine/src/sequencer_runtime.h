// SPDX-License-Identifier: AGPL-3.0-or-later
// Varactor real-time lock-free 32-step Polymetric Parameter-Lock Sequencer & 7-Pattern Arpeggiator.
#pragma once

#include "vr/params.h"
#include "vr/sequencer.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vr::dsp {

struct SeqEvent {
    enum class Kind : std::uint8_t { none, noteOn, noteOff, slideTo };
    Kind kind = Kind::none;
    int midiNote = 60;
    int prevMidiNote = -1;
    float velocity = 0.8f;
    bool accent = false;
    bool slide = false;
    float foldLock = 0.0f;
    float cutoffLock = 0.0f;
    float pingLock = 0.0f;
};

struct SeqEventQueue {
    static constexpr int kCap = 16;
    std::array<SeqEvent, kCap> items{};
    int count = 0;

    void clear() noexcept HBA_NONBLOCKING { count = 0; }
    void push(const SeqEvent& ev) noexcept HBA_NONBLOCKING {
        if (count < kCap)
            items[static_cast<std::size_t>(count++)] = ev;
    }
};

struct SequencerRuntime {
    static constexpr int kMaxHeld = 16;

    // Physically held MIDI keys (in insertion order)
    std::array<int, kMaxHeld> heldNotes{};
    std::array<float, kMaxHeld> heldVels{};
    int heldCount = 0;

    // Effective active pool (equals heldNotes, or latched chord when seqLatch is on)
    std::array<int, kMaxHeld> poolNotes{};
    std::array<float, kMaxHeld> poolVels{};
    int poolCount = 0;
    bool latchReplacing = false;

    // Currently sounding sequencer/arp notes (up to 8 for Chord arp)
    std::array<int, 8> activeNotes{};
    int activeNoteCount = 0;
    bool prevStepSlid = false;

    // Timing state
    double phaseSteps = 0.0; // Continuous step phase in [0, inf)
    std::int64_t currentStepIdx = -1;
    int currentRatchetFired = 0;
    bool currentStepSkipped = false;
    bool gateOpen = false;
    bool running = false;
    bool prevHostPlaying = false;
    double prevHostPpq = 0.0;
    bool hasHostPpq = false;

    // Live per-step lock state exported to modulation matrix & UI telemetry
    int pitchStep = -1;
    int lockStep = -1;
    float stepPhase01 = 0.0f;
    float liveFoldLock = 0.0f;
    float liveCutoffLock = 0.0f;
    float liveAccent = 0.0f;
    float livePingLock = 0.0f;

    // Arp step state
    std::uint32_t arpRng = 0x9E3779B9u;
    int lastRootNote = 48;

    void reset() noexcept HBA_NONBLOCKING {
        heldCount = 0;
        poolCount = 0;
        latchReplacing = false;
        activeNoteCount = 0;
        prevStepSlid = false;
        phaseSteps = 0.0;
        currentStepIdx = -1;
        currentRatchetFired = 0;
        currentStepSkipped = false;
        gateOpen = false;
        running = false;
        prevHostPlaying = false;
        prevHostPpq = 0.0;
        hasHostPpq = false;
        pitchStep = -1;
        lockStep = -1;
        stepPhase01 = 0.0f;
        liveFoldLock = 0.0f;
        liveCutoffLock = 0.0f;
        liveAccent = 0.0f;
        livePingLock = 0.0f;
        arpRng = 0x9E3779B9u;
        lastRootNote = 48;
    }

    void keyDown(int midiNote, float vel, bool latch) noexcept HBA_NONBLOCKING {
        const bool wasEmpty = (heldCount == 0);
        // Add to held list (deduplicated)
        bool found = false;
        for (int i = 0; i < heldCount; ++i) {
            if (heldNotes[static_cast<std::size_t>(i)] == midiNote) {
                heldVels[static_cast<std::size_t>(i)] = vel;
                found = true;
                break;
            }
        }
        if (!found && heldCount < kMaxHeld) {
            heldNotes[static_cast<std::size_t>(heldCount)] = midiNote;
            heldVels[static_cast<std::size_t>(heldCount)] = vel;
            ++heldCount;
        }
        lastRootNote = midiNote;

        if (latch) {
            if (wasEmpty) {
                // Starting a brand-new latched chord replaces the old latched pool.
                poolCount = 0;
                latchReplacing = true;
            }
            bool inPool = false;
            for (int i = 0; i < poolCount; ++i) {
                if (poolNotes[static_cast<std::size_t>(i)] == midiNote) {
                    poolVels[static_cast<std::size_t>(i)] = vel;
                    inPool = true;
                    break;
                }
            }
            if (!inPool && poolCount < kMaxHeld) {
                poolNotes[static_cast<std::size_t>(poolCount)] = midiNote;
                poolVels[static_cast<std::size_t>(poolCount)] = vel;
                ++poolCount;
            }
        } else {
            syncPoolFromHeld();
        }

        if (!running) {
            phaseSteps = 0.0;
            currentStepIdx = -1;
            currentRatchetFired = 0;
            prevStepSlid = false;
            arpRng = 0x9E3779B9u ^ static_cast<std::uint32_t>(midiNote * 7919);
        }
    }

    void keyUp(int midiNote, bool latch) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < heldCount; ++i) {
            if (heldNotes[static_cast<std::size_t>(i)] == midiNote) {
                for (int j = i; j + 1 < heldCount; ++j) {
                    heldNotes[static_cast<std::size_t>(j)] = heldNotes[static_cast<std::size_t>(j + 1)];
                    heldVels[static_cast<std::size_t>(j)] = heldVels[static_cast<std::size_t>(j + 1)];
                }
                --heldCount;
                break;
            }
        }
        if (!latch) {
            syncPoolFromHeld();
        } else if (heldCount == 0) {
            latchReplacing = false;
        }
    }

    void clearAll(SeqEventQueue& out) noexcept HBA_NONBLOCKING {
        releaseActiveNotes(out);
        heldCount = 0;
        poolCount = 0;
        running = false;
        pitchStep = -1;
        lockStep = -1;
        prevStepSlid = false;
        currentStepIdx = -1;
    }

    void syncPoolFromHeld() noexcept HBA_NONBLOCKING {
        poolCount = heldCount;
        for (int i = 0; i < heldCount; ++i) {
            poolNotes[static_cast<std::size_t>(i)] = heldNotes[static_cast<std::size_t>(i)];
            poolVels[static_cast<std::size_t>(i)] = heldVels[static_cast<std::size_t>(i)];
        }
    }

    void releaseActiveNotes(SeqEventQueue& out) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < activeNoteCount; ++i) {
            SeqEvent ev{};
            ev.kind = SeqEvent::Kind::noteOff;
            ev.midiNote = activeNotes[static_cast<std::size_t>(i)];
            out.push(ev);
        }
        activeNoteCount = 0;
        gateOpen = false;
    }

    // Build sorted note list across 1..4 octaves for Arp modes.
    int buildArpList(std::array<int, 64>& list, int octaves, ArpPattern pattern) const noexcept HBA_NONBLOCKING {
        if (poolCount <= 0)
            return 0;
        std::array<int, kMaxHeld> base{};
        for (int i = 0; i < poolCount; ++i)
            base[static_cast<std::size_t>(i)] = poolNotes[static_cast<std::size_t>(i)];

        if (pattern != ArpPattern::order) {
            // Simple insertion sort (N <= 16, zero allocations, nonblocking)
            for (int i = 1; i < poolCount; ++i) {
                const int key = base[static_cast<std::size_t>(i)];
                int j = i - 1;
                while (j >= 0 && base[static_cast<std::size_t>(j)] > key) {
                    base[static_cast<std::size_t>(j + 1)] = base[static_cast<std::size_t>(j)];
                    --j;
                }
                base[static_cast<std::size_t>(j + 1)] = key;
            }
        }

        const int octCount = std::clamp(octaves, 1, 4);
        int n = 0;
        for (int o = 0; o < octCount; ++o) {
            for (int i = 0; i < poolCount && n < 64; ++i) {
                list[static_cast<std::size_t>(n++)] = std::clamp(base[static_cast<std::size_t>(i)] + 12 * o, 0, 127);
            }
        }
        return n;
    }

    // Advance sequencer by `numSamples` control-chunk samples; emits sample-accurate block events.
    void advance(int numSamples, double sampleRate, double bpm, bool hostPlaying, double hostPpq,
                 const Params& params, const SeqPattern& pattern, SeqEventQueue& out) noexcept HBA_NONBLOCKING {
        out.clear();
        const auto mode = static_cast<SeqMode>(params.choice(ParamId::seqMode));
        const bool latch = params.on(ParamId::seqLatch);

        // Stopping DAW transport halts latched-only playback when no physical keys are held!
        if (prevHostPlaying && !hostPlaying && heldCount == 0 && poolCount > 0) {
            poolCount = 0;
            latchReplacing = false;
            releaseActiveNotes(out);
            running = false;
        }
        prevHostPlaying = hostPlaying;

        if (!latch && poolCount != heldCount)
            syncPoolFromHeld();

        if (mode == SeqMode::off) {
            if (running || activeNoteCount > 0) {
                releaseActiveNotes(out);
                running = false;
                hasHostPpq = false;
                pitchStep = -1;
                lockStep = -1;
                liveFoldLock = 0.0f;
                liveCutoffLock = 0.0f;
                liveAccent = 0.0f;
                livePingLock = 0.0f;
            }
            return;
        }

        // Determine whether sequencer should be running right now.
        const bool freeRunSeq = (mode == SeqMode::seq && latch && hostPlaying);
        const bool shouldRun = (poolCount > 0) || freeRunSeq;
        if (!shouldRun) {
            if (running || activeNoteCount > 0) {
                releaseActiveNotes(out);
                running = false;
                hasHostPpq = false;
                pitchStep = -1;
                lockStep = -1;
                prevStepSlid = false;
                currentStepIdx = -1;
                currentStepSkipped = false;
                liveFoldLock = 0.0f;
                liveCutoffLock = 0.0f;
                liveAccent = 0.0f;
                livePingLock = 0.0f;
            }
            return;
        }

        const double safeFs = std::max(sampleRate, 8000.0);
        const double safeBpm = std::clamp(bpm, 30.0, 300.0);
        const int rateIdx = params.choice(ParamId::seqRate);
        const double stepQuarters = kSeqRateQuarters[static_cast<std::size_t>(std::clamp(rateIdx, 0, 7))];
        const double stepsPerSecond = (safeBpm / 60.0) / stepQuarters;
        const double deltaSteps = (static_cast<double>(numSamples) / safeFs) * stepsPerSecond;
        const double swingAmt = std::clamp(static_cast<double>(params[ParamId::seqSwing]), 0.0, 1.0) * 0.32;
        const double splitPoint = 1.0 + swingAmt; // 1.0 .. 1.32

        auto swungIndexAt = [splitPoint](double ph) noexcept HBA_NONBLOCKING -> std::int64_t {
            const double pairPos = std::floor(ph * 0.5) * 2.0;
            const double withinPair = ph - pairPos;
            return (withinPair < splitPoint) ? static_cast<std::int64_t>(pairPos)
                                             : (static_cast<std::int64_t>(pairPos) + 1);
        };

        bool jumpedTransport = false;
        if (!running) {
            running = true;
            if (hostPlaying && hostPpq >= 0.0 && freeRunSeq) {
                phaseSteps = hostPpq / stepQuarters;
            } else {
                phaseSteps = 0.0;
            }
            currentStepIdx = swungIndexAt(phaseSteps) - 1;
            currentRatchetFired = 0;
            currentStepSkipped = false;
            prevStepSlid = false;
            prevHostPpq = hostPpq;
            hasHostPpq = hostPlaying;
            jumpedTransport = true;
        } else if (hostPlaying && hostPpq >= 0.0) {
            // Detect Ableton Live loop wraps or Arrangement seeks while running.
            const double expectedBeats = (static_cast<double>(numSamples) / safeFs) * (safeBpm / 60.0);
            if (hasHostPpq && (hostPpq < prevHostPpq - 1.0e-4 ||
                               std::abs(hostPpq - (prevHostPpq + expectedBeats)) > 0.12)) {
                releaseActiveNotes(out);
                phaseSteps = hostPpq / stepQuarters;
                currentStepIdx = swungIndexAt(phaseSteps) - 1;
                currentRatchetFired = 0;
                currentStepSkipped = false;
                prevStepSlid = false;
                jumpedTransport = true;
            }
            prevHostPpq = hostPpq;
            hasHostPpq = true;
        } else {
            hasHostPpq = false;
        }

        const double gateFrac = std::clamp(static_cast<double>(params[ParamId::seqGate]), 0.05, 1.0);
        const int pitchLen = std::clamp(static_cast<int>(std::lround(params[ParamId::seqPitchLen])), 1, kSeqMaxSteps);
        const int lockLen = std::clamp(static_cast<int>(std::lround(params[ParamId::seqLockLen])), 1, kSeqMaxSteps);
        const int transpose = std::clamp(static_cast<int>(std::lround(params[ParamId::seqTranspose])), -24, 24);
        const float lockDepth = std::clamp(params[ParamId::seqLockDepth], 0.0f, 1.0f);

        // Apply swing distortion to step phase: odd steps start slightly later.
        const double pairPos = std::floor(phaseSteps * 0.5) * 2.0;
        const double withinPair = phaseSteps - pairPos; // [0, 2)
        std::int64_t swungIdx = 0;
        double fracInStep = 0.0;
        if (withinPair < splitPoint) {
            swungIdx = static_cast<std::int64_t>(pairPos);
            fracInStep = withinPair / splitPoint;
        } else {
            swungIdx = static_cast<std::int64_t>(pairPos) + 1;
            fracInStep = (withinPair - splitPoint) / std::max(0.1, 2.0 - splitPoint);
        }
        stepPhase01 = static_cast<float>(std::clamp(fracInStep, 0.0, 1.0));

        const int pStep = static_cast<int>((swungIdx % pitchLen + pitchLen) % pitchLen);
        const int lStep = static_cast<int>((swungIdx % lockLen + lockLen) % lockLen);
        pitchStep = pStep;
        lockStep = lStep;

        const auto& pData = pattern.steps[static_cast<std::size_t>(pStep)];
        const auto& lData = pattern.steps[static_cast<std::size_t>(lStep)];

        const bool useLocks = (mode == SeqMode::seq || mode == SeqMode::arpLock);
        const int ratchet = useLocks ? std::clamp<int>(lData.ratchet, 1, 4) : 1;

        auto triggerCurrentStep = [&](bool isRatchet) noexcept HBA_NONBLOCKING {
            if (isRatchet && currentStepSkipped)
                return;
            // Deterministic step probability check
            if (useLocks && lData.prob < 100 && !isRatchet) {
                const std::uint32_t h = (static_cast<std::uint32_t>(swungIdx) * 2654435761u) ^
                                        (static_cast<std::uint32_t>(lStep) * 1597334677u);
                if (static_cast<int>(h % 100u) >= static_cast<int>(lData.prob)) {
                    currentStepSkipped = true;
                    if (!prevStepSlid)
                        releaseActiveNotes(out);
                    prevStepSlid = false;
                    return;
                }
            }
            if (!isRatchet)
                currentStepSkipped = false;

            if (mode == SeqMode::seq && !pData.active) {
                releaseActiveNotes(out);
                prevStepSlid = false;
                liveAccent = 0.0f;
                return;
            }

            // Compute lock values
            const bool stepAccent = useLocks ? lData.accent : false;
            const bool stepSlide = useLocks ? lData.slide : false;
            const float fLock = useLocks ? lData.foldLock * lockDepth : 0.0f;
            const float cLock = useLocks ? lData.cutoffLock * lockDepth : 0.0f;
            const float pLock = useLocks ? lData.pingLock * lockDepth : 0.0f;

            liveFoldLock = fLock;
            liveCutoffLock = cLock;
            liveAccent = stepAccent ? 1.0f : 0.0f;
            livePingLock = pLock;

            const float baseVel = (poolCount > 0) ? poolVels[0] : 0.82f;
            const float vel = std::clamp(stepAccent ? std::max(baseVel, 0.96f) : baseVel * 0.85f, 0.15f, 1.0f);

            if (mode == SeqMode::seq) {
                const int root = (poolCount > 0) ? poolNotes[static_cast<std::size_t>(poolCount - 1)] : 48;
                const int note = std::clamp(root + static_cast<int>(pData.semi) + transpose, 12, 115);

                if (prevStepSlid && !isRatchet && activeNoteCount > 0) {
                    // Authentic 303 slide: glide pitch into new note without releasing gate!
                    SeqEvent ev{};
                    ev.kind = SeqEvent::Kind::slideTo;
                    ev.midiNote = note;
                    ev.prevMidiNote = activeNotes[0];
                    ev.velocity = vel;
                    ev.accent = stepAccent;
                    ev.slide = true;
                    ev.foldLock = fLock;
                    ev.cutoffLock = cLock;
                    ev.pingLock = pLock;
                    out.push(ev);
                    activeNotes[0] = note;
                    activeNoteCount = 1;
                } else {
                    releaseActiveNotes(out);
                    SeqEvent ev{};
                    ev.kind = SeqEvent::Kind::noteOn;
                    ev.midiNote = note;
                    ev.velocity = vel;
                    ev.accent = stepAccent;
                    ev.slide = false;
                    ev.foldLock = fLock;
                    ev.cutoffLock = cLock;
                    ev.pingLock = pLock;
                    out.push(ev);
                    activeNotes[0] = note;
                    activeNoteCount = 1;
                }
                gateOpen = true;
                prevStepSlid = stepSlide;
            } else {
                // Arp or Arp+Lock
                const auto pat = static_cast<ArpPattern>(params.choice(ParamId::arpPattern));
                const int octaves = params.choice(ParamId::arpOctaves) + 1;
                std::array<int, 64> list{};
                const int count = buildArpList(list, octaves, pat);
                if (count <= 0)
                    return;

                // In Arp+Lock mode, inactive steps in lock lane can act as rhythmic rests if pattern has rests,
                // OR always play if Arp mode. Keep Arp+Lock always rhythmic & dense by respecting active if >= 4 steps active.
                if (pat == ArpPattern::chord) {
                    releaseActiveNotes(out);
                    const int chordN = std::min(poolCount, 6);
                    for (int i = 0; i < chordN; ++i) {
                        const int note = std::clamp(poolNotes[static_cast<std::size_t>(i)] + transpose, 12, 115);
                        SeqEvent ev{};
                        ev.kind = SeqEvent::Kind::noteOn;
                        ev.midiNote = note;
                        ev.velocity = vel;
                        ev.accent = stepAccent;
                        ev.foldLock = fLock;
                        ev.cutoffLock = cLock;
                        ev.pingLock = pLock;
                        out.push(ev);
                        activeNotes[static_cast<std::size_t>(i)] = note;
                    }
                    activeNoteCount = chordN;
                    gateOpen = true;
                    prevStepSlid = false;
                    return;
                }

                int pickIdx = 0;
                bool acidAccent = stepAccent;
                bool acidSlide = stepSlide;
                const int idx = static_cast<int>(swungIdx >= 0 ? swungIdx : 0);

                switch (pat) {
                case ArpPattern::up:
                case ArpPattern::order:
                    pickIdx = idx % count;
                    break;
                case ArpPattern::down:
                    pickIdx = (count - 1) - (idx % count);
                    break;
                case ArpPattern::upDown: {
                    if (count <= 1) {
                        pickIdx = 0;
                    } else {
                        const int span = 2 * (count - 1);
                        const int pos = idx % span;
                        pickIdx = (pos < count) ? pos : (span - pos);
                    }
                    break;
                }
                case ArpPattern::random: {
                    // Deterministic xorshift step selection
                    arpRng ^= arpRng << 13u;
                    arpRng ^= arpRng >> 17u;
                    arpRng ^= arpRng << 5u;
                    pickIdx = static_cast<int>(arpRng % static_cast<std::uint32_t>(count));
                    break;
                }
                case ArpPattern::acid: {
                    // Iconic 16-step acid leap table (base, octave leaps, fifth bounces, accents & slides)
                    constexpr std::array<int, 16> kAcidJump{0, 0, 1, 0, 2, 1, 0, 3, 0, 2, 1, 0, 3, 1, 2, 0};
                    const int slot = idx & 15;
                    pickIdx = (kAcidJump[static_cast<std::size_t>(slot)] + (idx / 16)) % count;
                    if (slot == 0 || slot == 4 || slot == 9 || slot == 12)
                        acidAccent = true;
                    if (slot == 2 || slot == 6 || slot == 13)
                        acidSlide = true;
                    break;
                }
                case ArpPattern::chord:
                case ArpPattern::count:
                    break;
                }

                const int note = std::clamp(list[static_cast<std::size_t>(pickIdx)] + transpose, 12, 115);
                if (acidAccent)
                    liveAccent = 1.0f;

                if (prevStepSlid && !isRatchet && activeNoteCount > 0) {
                    SeqEvent ev{};
                    ev.kind = SeqEvent::Kind::slideTo;
                    ev.midiNote = note;
                    ev.prevMidiNote = activeNotes[0];
                    ev.velocity = std::clamp(acidAccent ? 0.98f : vel, 0.2f, 1.0f);
                    ev.accent = acidAccent;
                    ev.slide = true;
                    ev.foldLock = fLock;
                    ev.cutoffLock = cLock;
                    ev.pingLock = pLock;
                    out.push(ev);
                    activeNotes[0] = note;
                    activeNoteCount = 1;
                } else {
                    releaseActiveNotes(out);
                    SeqEvent ev{};
                    ev.kind = SeqEvent::Kind::noteOn;
                    ev.midiNote = note;
                    ev.velocity = std::clamp(acidAccent ? 0.98f : vel, 0.2f, 1.0f);
                    ev.accent = acidAccent;
                    ev.slide = false;
                    ev.foldLock = fLock;
                    ev.cutoffLock = cLock;
                    ev.pingLock = pLock;
                    out.push(ev);
                    activeNotes[0] = note;
                    activeNoteCount = 1;
                }
                gateOpen = true;
                prevStepSlid = acidSlide;
            }
        };

        // Did we advance forward into a new step? (Guarded against live Swing moving swungIdx backwards!)
        if (swungIdx > currentStepIdx || (jumpedTransport && swungIdx != currentStepIdx)) {
            currentStepIdx = swungIdx;
            currentRatchetFired = 1;
            currentStepSkipped = false;
            triggerCurrentStep(false);
        } else if (swungIdx == currentStepIdx) {
            // Check sub-step ratchets
            const int desiredRatch = 1 + static_cast<int>(std::floor(fracInStep * static_cast<double>(ratchet)));
            if (desiredRatch > currentRatchetFired && desiredRatch <= ratchet) {
                currentRatchetFired = desiredRatch;
                triggerCurrentStep(true);
            }
            // Check gate-off (skip if current step slides into next step!)
            const double subStepFrac = fracInStep * static_cast<double>(ratchet) -
                                       std::floor(fracInStep * static_cast<double>(ratchet));
            if (gateOpen && !prevStepSlid && subStepFrac >= gateFrac) {
                releaseActiveNotes(out);
            }
        }

        phaseSteps += deltaSteps;
    }
};

} // namespace vr::dsp
