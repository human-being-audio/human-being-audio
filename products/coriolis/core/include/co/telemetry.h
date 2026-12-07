// SPDX-License-Identifier: AGPL-3.0-or-later
// Engine telemetry snapshot published once per block to the UI through a lock-free TelemetryChannel.
#pragma once

#include "co/modulation.h"
#include "co/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <type_traits>

namespace co {

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    float bpm = 172.0f;
    bool active = false;
    int note = -1;
    bool noteHeld = false;

    float envLevel = 0.0f;
    float duckGain = 1.0f;
    float effectiveMorph = 0.25f;
    float effectiveSwirl = 0.35f;
    float tankGain = 1.0f;

    std::array<float, kNodeCount> nodeLevel{};  // live per-node RMS (0..1)
    std::array<float, kNodeCount> nodePhase{};  // live LFO / orbital angle (0..1)
    std::array<float, kNodeCount> nodeStateX{}; // Doppler X / Van der Pol X / Phaser sweep (-1..1)
    std::array<float, kNodeCount> nodeStateY{}; // Doppler Y / Van der Pol Y / Halo contour (-1..1)

    float fbEnergyBtoA = 0.0f;
    float fbEnergyDtoC = 0.0f;
    float fbEnergySpiral = 0.0f;

    float inPeakL = 0.0f;
    float inPeakR = 0.0f;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float gainReductionDb = 0.0f;

    std::array<float, kParamCount> played{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modValue{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>, "TelemetrySnapshot crosses TelemetryChannel by copy");

} // namespace co
