// SPDX-License-Identifier: AGPL-3.0-or-later
// Real-time lock-free telemetry snapshot pushed from Engine to UI for the 3D Wavefolder Pleat Manifold,
// glowing CdS Vactrol Photocell Halo Ring, Acid Filter + 48-band Spectrum, and Live Polymetric Step Ribbon.
#pragma once

#include "vr/modulation.h"
#include "vr/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>

namespace vr {

inline constexpr int kTelemetryWavePts = 128;
inline constexpr int kTelemetrySpecBins = 48;

struct VoiceTelemetry {
    bool active = false;
    int midiNote = 60;
    float ampEnv = 0.0f;
    float vactrolG = 0.0f;
    float foldDrive = 0.0f;
};

struct TelemetrySnapshot {
    float peakL = 0.0f;
    float peakR = 0.0f;
    float limiterGrDb = 0.0f;
    float stereoCorr = 1.0f;

    // Live music-reactive visual drivers (0..1)
    float ampEnvPeak = 0.0f;
    float modEnvPeak = 0.0f;
    float vactrolGlow = 0.0f;      // Peak CdS photocell conductance (0..1)
    float vactrolFast = 0.0f;      // Fast LED strike pulse component (0..1)
    float vactrolSlow = 0.0f;      // Slow CdS trap persistence tail (0..1)
    float accentSurge = 0.0f;      // Live wow-capacitor accent flash (0..1)
    float foldEnergy = 0.0f;       // Post-wavefolder RMS energy (0..1)
    float phaseSpin = 0.0f;        // Continuous music-reactive phase angle for 3D manifold parallax

    // Effective post-modulation parameters for truthful live display curves
    float effectiveFoldAmount = 0.32f;
    float effectiveFoldSym = 0.0f;
    float effectiveFmIndex = 0.24f;
    float effectiveLpgHz = 1800.0f;
    float effectiveLpgRes = 0.22f;
    float effectiveAcidHz = 3200.0f;
    float effectiveAcidRes = 0.32f;
    float effectiveNoteHz = 261.63f;

    // Live polymetric sequencer playheads (-1 when idle/off)
    int seqPitchStep = -1;
    int seqLockStep = -1;
    bool seqRunning = false;
    bool seqLatched = false;
    float seqStepPhase = 0.0f; // 0..1 progress within active step

    int activeVoices = 0;
    bool active = false;
    float sampleRate = 48000.0f;
    int oversampling = 2;

    std::array<VoiceTelemetry, kMaxVoices> voices{};
    std::array<float, kTelemetryWavePts> foldWave{}; // Post-wavefolder cycle snapshot for 3D pleat ribbon
    std::array<float, kTelemetryWavePts> outWaveL{};
    std::array<float, kTelemetryWavePts> outWaveR{};
    std::array<float, kTelemetrySpecBins> spectrum{};

    ModSends modSends{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModCount> modPhases{};
    std::array<float, kModCount> modValues{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    Params modulated{};
};

} // namespace vr
