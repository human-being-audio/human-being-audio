// SPDX-License-Identifier: AGPL-3.0-or-later
// What the engine publishes for the editor, once per block, through a TelemetryChannel: plain data in core so
// the interface reads it without linking the engine. Trivially copyable.
#pragma once

#include "dt/modulation.h"
#include "dt/modulators.h"
#include "dt/params.h"

#include <array>
#include <type_traits>

namespace dt {

// The newest hit as the engine played it (after its routes, the kit slot, Tight, Humanize and Zero-X).
struct HitReport {
    float baseHz = 52.0f;       // where the pitch sweep ends
    float startHz = 52.0f;      // where it starts (the pitch at the hit's first sample)
    float lengthMs = 145.0f;    // the hit's length
    float sweepOctaves = 0.0f;  // the pitch sweep's depth
    float force = 1.0f;         // Force as played
    float velocity = 1.0f;      // the hit's velocity, 0..1
    float boxCutDepthDb = 0.0f; // the box cut's depth as played (Box cut + 2.5 dB x Tight)
    int slot = 0;
    int note = 36;
    unsigned count = 0; // hits so far: changes with every hit
};

struct TelemetrySnapshot {
    // The meter: sample peaks at the output (after the ceiling), held and falling 20 dB/s; the true peak
    // (4x oversampled) of the kick bus before the reference sub, falling 20 dB/s; the ceiling's gain
    // reduction (dB, from the clipper itself), falling 40 dB/s.
    float peakL = 0.0f;
    float peakR = 0.0f;
    float truePeakDb = -60.0f;
    float rmsDb = -60.0f;
    float crestDb = 0.0f;
    float dcPercent = 0.0f;
    float limiterGrDb = 0.0f;

    // Sub-Link: the live sidechain's alignment.
    bool scActive = false;
    float scCorrelation = 0.0f;
    float scPeakDeltaDb = 0.0f;
    float scRootHz = 0.0f;

    int activeVoices = 0;
    int lastSlot = 0;
    int lastMidiNote = 36;
    int currentSeqStep = -1;
    // The gate: true while any voice sounds.
    bool sounding = false;
    // Seconds from the newest hit to the end of the last processed block, counted in samples by the engine (-1
    // before any hit): where a playhead over the hit stands, whatever the host's block timing.
    float sinceHit = -1.0f;

    std::array<float, kScopePoints> kickScope{};
    std::array<float, kScopePoints> scScope{};
    std::array<float, kScopePoints> sumScope{};
    // The hit the scopes above were captured after. A newer hit replaces `hit` at once, but the scopes only when its
    // 180 ms capture finishes (a hit sooner than that restarts it): Sub-Link's Match solves for this one.
    HitReport scopeHit{};

    // Every parameter as played: per-voice destinations as the newest voice plays them, destinations read at
    // the hit as the newest hit took them, the bus's as it plays them, wrapping ones wrapped into range;
    // everything else as set.
    std::array<float, kParamCount> played{};
    // Every source's level (the newest voice's for per-hit sources), every route's send now.
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    // Env 1, Env 2 (the newest voice's) and the LFO: phase 0..1 and what each sends.
    std::array<float, kModulatorCount> modPhase{};
    std::array<float, kModulatorCount> modValue{};
    HitReport hit{};
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>);

// One hit rendered off-line for the stage's picture (the live engine's chain, the newest settings).
struct PreviewSnapshot {
    std::array<float, kScopePoints> subWave{};
    std::array<float, kScopePoints> bodyWave{};
    std::array<float, kScopePoints> clickWave{};
    std::array<float, kScopePoints> sumWave{};
    std::array<float, kScopePoints> pitchNorm{};
    float effectiveLengthMs = 145.0f;
    float truePeakDb = -60.0f;
    float rmsDb = -60.0f;
    float crestDb = 0.0f;
    float dcPercent = 0.0f;
    float zeroCrossNorm = 1.0f;
};
static_assert(std::is_trivially_copyable_v<PreviewSnapshot>);

} // namespace dt
