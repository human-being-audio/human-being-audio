// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor real-time lock-free 32-step Polymetric Parameter-Lock Sequencer & 7-Pattern Arpeggiator.
#pragma once

#include "vr/params.h"
#include "vr/sequencer.h"

#include <hba/dsp/member_notes.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/transport_run.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vr::dsp {

// Keep the player's key across octave expansion and transposition. Two fingers
// can have the same pitch but independent expression and release times.
struct SeqKey {
    int note = 48;
    int member = 1;
    float velocity = 0.82f;
    bool down = true;
};

struct SeqPitch {
    SeqKey key{};
    int pitch = 48;
};

struct SeqEvent {
    SeqKey key{};
    int prevMember = 1;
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
    static constexpr int kMaxRatchet = 4;

    using Keys = std::array<SeqKey, kMaxHeld>;
    Keys held{}; // Physically held and sustained keys, in insertion order
    int heldCount = 0;
    Keys pool{}; // Held or latched chord
    int poolCount = 0;
    std::array<SeqPitch, 8> activeNotes{};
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

    // Seq with Latch on under a playing host: the song's position is the step phase
    bool followsHost = false;
    double songPpq = 0.0;
    double nextSongPpq = 0.0; // where the last chunk said the host would be now
    double songStepQuarters = 0.25;
    hba::dsp::TransportRun songRun{};

    // Live per-step lock state exported to modulation matrix & UI telemetry
    int pitchStep = -1;
    int lockStep = -1;
    float liveFoldLock = 0.0f;
    float liveCutoffLock = 0.0f;
    float liveAccent = 0.0f;
    float livePingLock = 0.0f;

    // Arp step state
    std::uint32_t arpRng = 0x9E3779B9u;

    void reset() noexcept HBA_NONBLOCKING {
        heldCount = 0;
        poolCount = 0;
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
        followsHost = false;
        songPpq = 0.0;
        nextSongPpq = 0.0;
        songStepQuarters = 0.25;
        songRun = {};
        pitchStep = -1;
        lockStep = -1;
        liveFoldLock = 0.0f;
        liveCutoffLock = 0.0f;
        liveAccent = 0.0f;
        livePingLock = 0.0f;
        arpRng = 0x9E3779B9u;
    }

    static void insert(Keys& keys, int& count, SeqKey key) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < count; ++i) {
            auto& old = keys[static_cast<std::size_t>(i)];
            if (old.note == key.note && old.member == key.member) {
                old = key;
                return;
            }
        }
        if (count < kMaxHeld)
            keys[static_cast<std::size_t>(count++)] = key;
    }

    void keyDown(int midiNote, float vel, bool latch, int member) noexcept HBA_NONBLOCKING {
        if (latch && heldCount == 0)
            poolCount = 0;
        const SeqKey key{midiNote, member, vel};
        insert(held, heldCount, key);
        if (latch)
            insert(pool, poolCount, key);
        else
            syncPoolFromHeld();

        if (!running) {
            phaseSteps = 0.0;
            currentStepIdx = -1;
            currentRatchetFired = 0;
            prevStepSlid = false;
            arpRng = 0x9E3779B9u ^ static_cast<std::uint32_t>(midiNote * 7919);
        }
    }

    void releaseUnheld(const hba::dsp::MemberPedals& pedals, bool latch) noexcept HBA_NONBLOCKING {
        int keep = 0;
        for (int i = 0; i < heldCount; ++i) {
            const auto key = held[static_cast<std::size_t>(i)];
            if (key.down || (key.member > 1 && pedals.holds(key.member)))
                held[static_cast<std::size_t>(keep++)] = key;
        }
        heldCount = keep;
        if (!latch)
            syncPoolFromHeld();
    }

    void keyUp(int midiNote, bool latch, int member, const hba::dsp::MemberPedals& pedals) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < heldCount; ++i) {
            auto& key = held[static_cast<std::size_t>(i)];
            if (key.note == midiNote && key.member == member)
                key.down = false;
        }
        releaseUnheld(pedals, latch);
    }

    // Forgets the keys of every member `letGo` names, held, latched or playing.
    template <class LetGo> void removeKeys(const LetGo& letGo) noexcept HBA_NONBLOCKING {
        const auto removeFrom = [&letGo](Keys& keys, int& count) noexcept HBA_NONBLOCKING {
            int keep = 0;
            for (int i = 0; i < count; ++i) {
                const auto key = keys[static_cast<std::size_t>(i)];
                if (!letGo(key.member))
                    keys[static_cast<std::size_t>(keep++)] = key;
            }
            count = keep;
        };
        removeFrom(held, heldCount);
        removeFrom(pool, poolCount);
        int keep = 0;
        for (int i = 0; i < activeNoteCount; ++i) {
            const auto voice = activeNotes[static_cast<std::size_t>(i)];
            if (!letGo(voice.key.member))
                activeNotes[static_cast<std::size_t>(keep++)] = voice;
        }
        activeNoteCount = keep;
    }

    void clearMember(int member) noexcept HBA_NONBLOCKING {
        removeKeys([member](int of) noexcept HBA_NONBLOCKING { return of == member; });
    }

    // Leaves only the keys Touch Play holds now, and what they play.
    void clearMidi() noexcept HBA_NONBLOCKING {
        removeKeys([](int of) noexcept HBA_NONBLOCKING { return of != hba::dsp::MemberNotes::kAudition; });
        syncPoolFromHeld();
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
        pool = held;
    }

    void releaseActiveNotes(SeqEventQueue& out) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < activeNoteCount; ++i) {
            SeqEvent ev{};
            ev.kind = SeqEvent::Kind::noteOff;
            const auto voice = activeNotes[static_cast<std::size_t>(i)];
            ev.midiNote = voice.pitch;
            ev.key = voice.key;
            out.push(ev);
        }
        activeNoteCount = 0;
        gateOpen = false;
    }

    // Build sorted note list across 1..4 octaves for Arp modes.
    int buildArpList(std::array<SeqPitch, 64>& list, int octaves, ArpPattern pattern) const noexcept HBA_NONBLOCKING {
        if (poolCount <= 0)
            return 0;
        auto base = pool;
        if (pattern != ArpPattern::order) {
            // Simple insertion sort (N <= 16, zero allocations, nonblocking)
            for (int i = 1; i < poolCount; ++i) {
                const auto key = base[static_cast<std::size_t>(i)];
                int j = i - 1;
                while (j >= 0 && base[static_cast<std::size_t>(j)].note > key.note) {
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
                const auto key = base[static_cast<std::size_t>(i)];
                list[static_cast<std::size_t>(n++)] = {key, std::clamp(key.note + 12 * o, 0, 127)};
            }
        }
        return n;
    }

    // Advance sequencer by `numSamples` control-chunk samples of a host's block that lasts `blockSeconds`; emits
    // sample-accurate block events.
    void advance(int numSamples, double sampleRate, double bpm, bool hostPlaying, double hostPpq, double blockSeconds,
                 const Params& params, const SeqPattern& pattern, SeqEventQueue& out) noexcept HBA_NONBLOCKING {
        out.clear();
        const auto mode = static_cast<SeqMode>(params.choice(ParamId::seqMode));
        const bool latch = params.on(ParamId::seqLatch);

        // Stopping DAW transport halts latched-only playback when no physical keys are held!
        if (prevHostPlaying && !hostPlaying && heldCount == 0 && poolCount > 0) {
            poolCount = 0;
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
        const double safeBpm = std::clamp(bpm, kMinBpm, kMaxBpm);
        const int rateIdx = params.choice(ParamId::seqRate);
        const double stepQuarters = kSeqRateQuarters[static_cast<std::size_t>(std::clamp(rateIdx, 0, 7))];
        const double stepsPerSecond = (safeBpm / 60.0) / stepQuarters;
        const double deltaSteps = (static_cast<double>(numSamples) / safeFs) * stepsPerSecond;
        const double swingAmt = std::clamp(static_cast<double>(params[ParamId::seqSwing]), 0.0, 1.0) * 0.32;
        const double splitPoint = 1.0 + swingAmt; // 1.0 .. 1.32

        // Swing makes the even steps longer, so the odd ones start later.
        struct Place {
            std::int64_t index;
            double frac;
        };
        const auto placeAt = [splitPoint](double ph) noexcept HBA_NONBLOCKING -> Place {
            const double pairPos = std::floor(ph * 0.5) * 2.0;
            const double withinPair = ph - pairPos; // [0, 2)
            if (withinPair < splitPoint)
                return {static_cast<std::int64_t>(pairPos), withinPair / splitPoint};
            return {static_cast<std::int64_t>(pairPos) + 1,
                    (withinPair - splitPoint) / std::max(0.1, 2.0 - splitPoint)};
        };

        bool jumpedTransport = false;
        const auto startAt = [&](double phase) noexcept HBA_NONBLOCKING {
            phaseSteps = phase;
            currentStepIdx = placeAt(phaseSteps).index - 1;
            currentRatchetFired = 0;
            currentStepSkipped = false;
            prevStepSlid = false;
            jumpedTransport = true;
        };
        const double chunkBeats = (static_cast<double>(numSamples) / safeFs) * (safeBpm / 60.0);

        if (freeRunSeq) {
            // A host's sum, or a triplet's division, can leave a line of the grid a hair before itself.
            constexpr double kOnTheLine = 1.0e-6;
            const auto songPhase = [&]() noexcept HBA_NONBLOCKING { return songPpq / stepQuarters + kOnTheLine; };
            const bool joins = !running || !followsHost;
            if (songRun.moved(joins ? 0.0 : hostPpq - nextSongPpq, safeBpm, blockSeconds) || joins) {
                releaseActiveNotes(out);
                songPpq = hostPpq;
                startAt(songPhase());
            } else {
                if (stepQuarters != songStepQuarters) {
                    // The note goes on to its gate, and the new grid strikes from its next line.
                    currentStepIdx = placeAt(songPhase()).index;
                    currentRatchetFired = kMaxRatchet;
                }
                // Never back, or a note just struck would read the end of the step before and close.
                songPpq = std::max(songPpq, hostPpq);
                phaseSteps = songPhase();
            }
            nextSongPpq = hostPpq + chunkBeats;
            songStepQuarters = stepQuarters;
            prevHostPpq = hostPpq;
            hasHostPpq = true;
        } else if (!running) {
            startAt(0.0);
            prevHostPpq = hostPpq;
            hasHostPpq = hostPlaying;
        } else if (hostPlaying && hostPpq >= 0.0) {
            // Detect Ableton Live loop wraps or Arrangement seeks while running.
            if (hasHostPpq &&
                (hostPpq < prevHostPpq - 1.0e-4 || std::abs(hostPpq - (prevHostPpq + chunkBeats)) > 0.12)) {
                releaseActiveNotes(out);
                startAt(hostPpq / stepQuarters);
            }
            prevHostPpq = hostPpq;
            hasHostPpq = true;
        } else {
            hasHostPpq = false;
        }
        running = true;
        followsHost = freeRunSeq;

        const double gateFrac = std::clamp(static_cast<double>(params[ParamId::seqGate]), 0.05, 1.0);
        const int pitchLen = std::clamp(static_cast<int>(std::lround(params[ParamId::seqPitchLen])), 1, kSeqMaxSteps);
        const int lockLen = std::clamp(static_cast<int>(std::lround(params[ParamId::seqLockLen])), 1, kSeqMaxSteps);
        const int transpose = std::clamp(static_cast<int>(std::lround(params[ParamId::seqTranspose])), -24, 24);
        const float lockDepth = std::clamp(params[ParamId::seqLockDepth], 0.0f, 1.0f);

        const auto place = placeAt(phaseSteps);
        const std::int64_t swungIdx = place.index;
        const double fracInStep = place.frac;

        const int pStep = static_cast<int>((swungIdx % pitchLen + pitchLen) % pitchLen);
        const int lStep = static_cast<int>((swungIdx % lockLen + lockLen) % lockLen);
        pitchStep = pStep;
        lockStep = lStep;

        const auto& pData = pattern.steps[static_cast<std::size_t>(pStep)];
        const auto& lData = pattern.steps[static_cast<std::size_t>(lStep)];

        const bool useLocks = (mode == SeqMode::seq || mode == SeqMode::arpLock);
        const int ratchet = useLocks ? std::clamp<int>(lData.ratchet, 1, kMaxRatchet) : 1;
        const int desiredRatch = 1 + static_cast<int>(std::floor(fracInStep * static_cast<double>(ratchet)));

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

            const auto stepVelocity = [&](SeqKey key) noexcept HBA_NONBLOCKING {
                const float baseVel = key.member > 1 || poolCount == 0 ? key.velocity : pool[0].velocity;
                return std::clamp(stepAccent ? std::max(baseVel, 0.96f) : baseVel * 0.85f, 0.15f, 1.0f);
            };

            if (mode == SeqMode::seq) {
                const auto key = poolCount > 0 ? pool[static_cast<std::size_t>(poolCount - 1)] : SeqKey{};
                const float vel = stepVelocity(key);
                const int root = key.note;
                const int note = std::clamp(root + static_cast<int>(pData.semi) + transpose, 12, 115);

                if (prevStepSlid && !isRatchet && activeNoteCount > 0) {
                    // Authentic 303 slide: glide pitch into new note without releasing gate!
                    SeqEvent ev{};
                    ev.kind = SeqEvent::Kind::slideTo;
                    ev.midiNote = note;
                    ev.key = key;
                    ev.prevMidiNote = activeNotes[0].pitch;
                    ev.prevMember = activeNotes[0].key.member;
                    ev.velocity = vel;
                    ev.accent = stepAccent;
                    ev.slide = true;
                    ev.foldLock = fLock;
                    ev.cutoffLock = cLock;
                    ev.pingLock = pLock;
                    out.push(ev);
                    activeNotes[0] = {key, note};
                    activeNoteCount = 1;
                } else {
                    releaseActiveNotes(out);
                    SeqEvent ev{};
                    ev.kind = SeqEvent::Kind::noteOn;
                    ev.midiNote = note;
                    ev.key = key;
                    ev.velocity = vel;
                    ev.accent = stepAccent;
                    ev.slide = false;
                    ev.foldLock = fLock;
                    ev.cutoffLock = cLock;
                    ev.pingLock = pLock;
                    out.push(ev);
                    activeNotes[0] = {key, note};
                    activeNoteCount = 1;
                }
                gateOpen = true;
                prevStepSlid = stepSlide;
            } else {
                // Arp or Arp+Lock
                const auto pat = static_cast<ArpPattern>(params.choice(ParamId::arpPattern));
                const int octaves = params.choice(ParamId::arpOctaves) + 1;
                std::array<SeqPitch, 64> list{};
                const int count = buildArpList(list, octaves, pat);
                if (count <= 0)
                    return;

                // In Arp+Lock mode, inactive steps in lock lane can act as rhythmic rests if pattern has rests,
                // OR always play if Arp mode. Keep Arp+Lock always rhythmic & dense by respecting active if >= 4 steps
                // active.
                if (pat == ArpPattern::chord) {
                    releaseActiveNotes(out);
                    const int chordN = std::min(poolCount, 6);
                    for (int i = 0; i < chordN; ++i) {
                        const auto key = pool[static_cast<std::size_t>(i)];
                        const float vel = stepVelocity(key);
                        const int note = std::clamp(key.note + transpose, 12, 115);
                        SeqEvent ev{};
                        ev.kind = SeqEvent::Kind::noteOn;
                        ev.midiNote = note;
                        ev.key = key;
                        ev.velocity = vel;
                        ev.accent = stepAccent;
                        ev.foldLock = fLock;
                        ev.cutoffLock = cLock;
                        ev.pingLock = pLock;
                        out.push(ev);
                        activeNotes[static_cast<std::size_t>(i)] = {key, note};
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

                const auto picked = list[static_cast<std::size_t>(pickIdx)];
                const auto key = picked.key;
                const float vel = stepVelocity(key);
                const int note = std::clamp(picked.pitch + transpose, 12, 115);
                if (acidAccent)
                    liveAccent = 1.0f;

                if (prevStepSlid && !isRatchet && activeNoteCount > 0) {
                    SeqEvent ev{};
                    ev.kind = SeqEvent::Kind::slideTo;
                    ev.midiNote = note;
                    ev.key = key;
                    ev.prevMidiNote = activeNotes[0].pitch;
                    ev.prevMember = activeNotes[0].key.member;
                    ev.velocity = std::clamp(acidAccent ? 0.98f : vel, 0.2f, 1.0f);
                    ev.accent = acidAccent;
                    ev.slide = true;
                    ev.foldLock = fLock;
                    ev.cutoffLock = cLock;
                    ev.pingLock = pLock;
                    out.push(ev);
                    activeNotes[0] = {key, note};
                    activeNoteCount = 1;
                } else {
                    releaseActiveNotes(out);
                    SeqEvent ev{};
                    ev.kind = SeqEvent::Kind::noteOn;
                    ev.midiNote = note;
                    ev.key = key;
                    ev.velocity = std::clamp(acidAccent ? 0.98f : vel, 0.2f, 1.0f);
                    ev.accent = acidAccent;
                    ev.slide = false;
                    ev.foldLock = fLock;
                    ev.cutoffLock = cLock;
                    ev.pingLock = pLock;
                    out.push(ev);
                    activeNotes[0] = {key, note};
                    activeNoteCount = 1;
                }
                gateOpen = true;
                prevStepSlid = acidSlide;
            }
        };

        // Did we advance forward into a new step? (Guarded against live Swing moving swungIdx backwards!)
        if (swungIdx > currentStepIdx || (jumpedTransport && swungIdx != currentStepIdx)) {
            currentStepIdx = swungIdx;
            // The song can be joined part way through a step, whose earlier ratchets have gone by.
            currentRatchetFired = freeRunSeq ? desiredRatch : 1;
            currentStepSkipped = false;
            triggerCurrentStep(false);
        } else if (swungIdx == currentStepIdx) {
            // Check sub-step ratchets
            if (desiredRatch > currentRatchetFired && desiredRatch <= ratchet) {
                currentRatchetFired = desiredRatch;
                triggerCurrentStep(true);
            }
            // Check gate-off (skip if current step slides into next step!)
            const double subStepFrac =
                fracInStep * static_cast<double>(ratchet) - std::floor(fracInStep * static_cast<double>(ratchet));
            if (gateOpen && !prevStepSlid && subStepFrac >= gateFrac) {
                releaseActiveNotes(out);
            }
        }

        phaseSteps += deltaSteps;
    }
};

} // namespace vr::dsp
