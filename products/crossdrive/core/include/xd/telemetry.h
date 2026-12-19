// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the engine publishes for the editor, once per block, through a TelemetryChannel: plain data in core so the
// interface reads it without linking the engine.
#pragma once

#include "xd/modulation.h"
#include "xd/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <type_traits>

namespace xd {

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    int oversampling = 4;
    // Whether something plays through it: input or detector above -80 dBFS in 300 ms, a follower tail, or a held key.
    // While it does the pictures follow the modulation; at rest they show the values as set.
    bool active = false;
    // The last note played (-1 before any), and whether a key is held.
    int note = -1;
    bool noteHeld = false;
    // The envelope follower's level (the Env source), 0..1.
    float envLevel = 0.0f;
    // The meter, over the block: sample peaks of the input (after Input gain) and of the output (after the
    // limiter, the last thing before the host), and the limiter's deepest gain reduction in dB (>= 0).
    float inPeakL = 0.0f;
    float inPeakR = 0.0f;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float gainReductionDb = 0.0f;

    // Peaks of the three driven bands, three pair interactions and three-way term before their returns.
    std::array<float, 7> stemPeaks{};
    // Modulated values at the end of the block, including the crossover and shaper smoothing.
    std::array<float, kParamCount> played{};
    // Every source's level and every route's send (its source through its map, times its amount) at that tick.
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    // Each Motion modulator: its phase 0..1, what it sends (its shape times its depth times Motion), its time as
    // played (routes to its speed, phase, swing... included) and the clock it read (quarter notes: the host's for
    // Sync, the note's for Retrig and Envelope; seconds for Free and Free R).
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modValue{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>, "TelemetrySnapshot crosses a TelemetryChannel by copy");

} // namespace xd
