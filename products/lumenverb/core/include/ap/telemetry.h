// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Engine telemetry snapshot published once per block to the UI through a lock-free TelemetryChannel.
#pragma once

#include "ap/modulation.h"
#include "ap/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <type_traits>

namespace ap {

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    float bpm = 172.0f;
    bool active = false;
    int note = -1;
    bool noteHeld = false;

    float envLevel = 0.0f;
    float duckGain = 1.0f;
    float chokeGate = 1.0f;    // 1 = open, 0 = shut
    float dvnLevel = 0.0f;     // live DVN chamber RMS (0..1)
    float fdnLevel = 0.0f;     // live FDN tail RMS (0..1)
    float tankGain = 1.0f;     // passive energy-tank multiplier (0..1)
    float wallVelocity = 0.0f; // signed Doppler wall motion rate (-1..1)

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

} // namespace ap
