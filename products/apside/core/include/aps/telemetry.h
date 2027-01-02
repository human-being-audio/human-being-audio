// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Real-time lock-free telemetry snapshot pushed from Apside's Engine to its UI:
//   - Live 4D Limit-Cycle Phase Portrait trajectory (x1, x2) + shadow plane (x3, x4)
//   - Live Jawari Curved-Bridge waveform, bouncing barrier displacement (bPos), and grazing impact energy
//   - Live 48-bin output spectrum, polyphonic voices, Motion clocks, and honest output meters
#pragma once

#include "aps/modulation.h"
#include "aps/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>

namespace aps {

inline constexpr int kTelemetryOrbitPts = 128;
inline constexpr int kTelemetryWavePts = 96;
inline constexpr int kTelemetrySpecBins = 48;

struct VoiceTelemetry {
    bool active = false;
    int midiNote = 60;
    float ampEnv = 0.0f;
    float brgEnv = 0.0f;
};

struct TelemetrySnapshot {
    float peakL = 0.0f;
    float peakR = 0.0f;
    float limiterGrDb = 0.0f;
    float stereoCorr = 1.0f;

    float ampEnvPeak = 0.0f;
    float brgEnvPeak = 0.0f;
    float modEnvPeak = 0.0f;

    // Effective live modulated oscillator & bridge values
    float effectivePinch = 0.34f;
    float effectiveBifurcate = 0.18f;
    float effectiveTorus = 0.12f;
    float effectiveCatch = 0.0f;

    float effectivePress = 0.32f;
    float effectiveCurve = 0.42f;
    float effectiveYield = 0.32f;
    float effectiveRecoil = 0.30f;
    float effectiveRecoilHz = 680.0f;
    float effectiveToneHz = 8200.0f;

    // Live Jawari bridge kinematics (L/R barrier displacement + impact kick energy)
    float bridgePosL = 0.0f;
    float bridgePosR = 0.0f;
    float bridgeImpact = 0.0f;

    int activeVoices = 0;
    bool active = false;
    float sampleRate = 48000.0f;
    int oversampling = 2;
    float bpm = 120.0f;

    std::array<VoiceTelemetry, kMaxVoices> voices{};

    // Live 4D phase-portrait ring sampled from the lead active voice
    std::array<float, kTelemetryOrbitPts> orbitX1{};
    std::array<float, kTelemetryOrbitPts> orbitX2{};
    std::array<float, kTelemetryOrbitPts> orbitX3{};
    std::array<float, kTelemetryOrbitPts> orbitX4{};

    // Live pre-bridge / post-bridge wave grazing the curved bridge
    std::array<float, kTelemetryWavePts> bridgeWaveIn{};
    std::array<float, kTelemetryWavePts> bridgeWaveOut{};

    std::array<float, kTelemetrySpecBins> spectrum{};

    std::array<float, kModSourceCount> source{};
    std::array<float, kModCount> modPhases{};
    std::array<float, kModCount> modValues{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    Params modulated{};
};

} // namespace aps
