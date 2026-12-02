// SPDX-License-Identifier: AGPL-3.0-or-later
// What the engine publishes for the editor, once per block: trivially copyable, so the plugin hands it
// from the audio thread to the editor through hba::host::TelemetryChannel without allocating or locking.
#pragma once

#include "sb/modulation.h"
#include "sb/params.h"

#include <array>
#include <cstdint>
#include <type_traits>

namespace sb {

struct TelemetrySnapshot {
    // The 40 ms transient microscope of the last hit (256 points over 0..40 ms, latency compensated): each
    // layer after its alignment delay, and the output.
    std::array<float, kScopeSamples> bodyWave{};
    std::array<float, kScopeSamples> shellWave{};
    std::array<float, kScopeSamples> wireWave{};
    std::array<float, kScopeSamples> sumWave{};
    float scopePeak = 1.0f;
    float crestDb = 0.0f;
    // How the layers sum below 700 Hz over the first 14 ms: 0 cancelling, 50 unrelated, 100 in phase.
    float phaseLockPct = 100.0f;

    // The 24 shell modes' amplitudes now (the loudest voice's), 0..1.
    std::array<float, kModeCount> modeEnergy{};

    // Every parameter as played: the routes applied (for the newest voice; the value its hit took for one
    // read at the hit, the shared value for one read per block), and the performance parameters' moves
    // (sb/performance.h). Parameters routes cannot reach read as set.
    std::array<float, kParamCount> played{};
    // Each source's level now (the newest voice's for envelopes, velocity, note and Random), and each
    // route's send (its source through its map, times its amount; 0 when inactive).
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    // Where each drawn curve's playhead is (Env 1, Env 2, LFO), 0..1; negative when it is not playing
    // (an envelope with no voice sounding; the LFO when its shape is not Custom).
    std::array<float, kModCurveCount> curvePhase{-1.0f, -1.0f, -1.0f};

    // The output's sample peaks over the block (after the limiter, the last thing before the host), and
    // the limiter's gain reduction in dB (0 when it is not reducing; it reduces only above its ceiling).
    float peakL = 0.0f;
    float peakR = 0.0f;
    float gainReductionDb = 0.0f;

    // The last hit.
    float lastFundamentalHz = 185.0f;
    float lastVelocity = 1.0f;
    int lastArticulation = 0;
    std::uint32_t triggerCount = 0;
    // Seconds from the last hit to the end of the last processed block, counted in samples by the engine (-1
    // before any hit): where a playhead over the hit stands, whatever the host's block timing.
    float sinceHit = -1.0f;
    // Whether any voice is sounding (the gate).
    bool active = false;
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>);

} // namespace sb
