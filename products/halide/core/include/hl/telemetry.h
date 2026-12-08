// SPDX-License-Identifier: AGPL-3.0-or-later
// Real-time lock-free telemetry snapshot pushed from Engine to UI for the Hero Optical Prism,
// live dual-filter spectrum, polyphonic voice indicators, envelopes, and honest meters.
#pragma once

#include "hl/modulation.h"
#include "hl/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>

namespace hl {

inline constexpr int kTelemetryWavePts = 128;
inline constexpr int kTelemetrySpecBins = 48;

struct VoiceTelemetry {
    bool active = false;
    int midiNote = 60;
    float ampEnv = 0.0f;
    float fltEnv = 0.0f;
    float modEnv = 0.0f;
    float pan = 0.0f;
};

struct TelemetrySnapshot {
    float peakL = 0.0f;
    float peakR = 0.0f;
    float rmsDb = -100.0f;
    float limiterGrDb = 0.0f;
    float stereoCorr = 1.0f;
    float stereoWidth = 0.0f;
    float cpuLoad = 0.0f;

    float ampEnvPeak = 0.0f;
    float fltEnvPeak = 0.0f;
    float modEnvPeak = 0.0f;
    float strikeActivity = 0.0f;

    float effectivePos = 0.32f;
    float effectiveWarp = 0.16f;
    float effectiveFm = 0.18f;
    float effectiveF1Hz = 3800.0f;
    float effectiveF1Res = 0.24f;
    float effectiveF2Hz = 7600.0f;
    float effectiveF2Res = 0.16f;

    int activeVoices = 0;
    int lastMidiNote = 60;
    bool active = false;
    float sampleRate = 48000.0f;
    int oversampling = 2;

    std::array<VoiceTelemetry, kMaxVoices> voices{};
    std::array<float, kTelemetryWavePts> oscWave{};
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

} // namespace hl
