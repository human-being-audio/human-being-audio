// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the engine publishes for the editor, once per block, through a TelemetryChannel: plain data in core so the
// interface reads it without linking the engine.
#pragma once

#include "st/heard.h"
#include "st/modulation.h"
#include "st/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <type_traits>

namespace st {

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    // Whether something plays: the host's transport, sound above -80 dBFS in the last 300 ms, a held key, or an onset
    // still falling. While it does the pictures follow the modulation; at rest they show the values as set, and the
    // Motion modulators hold still, so a stopped song is a still picture.
    bool active = false;
    // The last note played (-1 before any), and whether a key is held.
    int note = -1;
    bool noteHeld = false;
    // The input's sample peaks over the block.
    float inPeakL = 0.0f;
    float inPeakR = 0.0f;
    Heard heard{};

    // Modulated values at the end of the block; the eight scene controls among them are what the Screen receives.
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

} // namespace st
