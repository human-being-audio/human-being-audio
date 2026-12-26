// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lock-free telemetry snapshot published from Hatflux's audio thread to the GPU Visage UI.
#pragma once

#include "ss/dsp_law.h"
#include "ss/modulation.h"
#include "ss/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>

namespace ss {

inline constexpr int kTelemetrySpecBins = 48;
inline constexpr int kTelemetryParticles = 24;

struct Telemetry {
    bool active = false;
    int activeVoices = 0;
    float sampleRate = 48000.0f;
    float peakL = 0.0f;
    float peakR = 0.0f;
    float limiterGrDb = 0.0f;
    float clutchGap = 0.18f;   // Live physical hi-hat clutch opening (0=tight closed, 1=wide open)
    float shimmerGlow = 0.0f;  // Live bronze plate shimmer energy (0..1)
    float rivetSpark = 0.0f;   // Live sizzle rivet bounce flash (0..1)
    float shakerEnergy = 0.0f; // Live PhISEM particle activity (0..1)
    float chokeFlash = 0.0f;   // Flash indicator when physical hi-hat choke clamps open ring
    float effectiveBpHz = 7200.0f; // Where the newest metal hit's band-pass sits, or the next one's setting
    float metalHz = 360.0f;        // The same hit's cluster frequency, its note and tuning in
    float effectiveHpHz = 460.0f;
    float lastStrikePos = 0.58f;
    int lastLane = 0; // 0=HAT, 1=SHK, 2=CYM, 3=MET
    std::array<int, kGrooveLanes> stepPos{-1, -1, -1, -1};
    std::array<float, kModCount> modValues{};
    std::array<float, kModCount> modPhases{};
    std::array<float, kModCount> modClock{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<float, kModSourceCount> source{};
    std::array<float, law::kMetalOscCount> metalAmps{};
    bool plateRings = false;
    law::PlateHit plate{};                            // The newest hit still ringing on the plate
    std::array<float, law::kPlateBands> plateBands{}; // How loud each band rings, the loudest hit's
    std::array<float, kTelemetrySpecBins> spectrum{};
    std::array<float, kTelemetryParticles> particleX{};
    std::array<float, kTelemetryParticles> particleY{};
    std::array<float, kTelemetryParticles> particleAmp{};
    std::array<float, kParamCount> played{};
};

} // namespace ss
