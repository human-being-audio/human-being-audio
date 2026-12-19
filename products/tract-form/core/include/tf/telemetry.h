// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tf/fseq.h"
#include "tf/modulation.h"
#include "tf/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>

namespace tf {

inline constexpr int kTelemetryWavePts = 128;
inline constexpr int kTelemetrySpecBins = 48;

struct VoiceTelemetry {
    bool active = false;
    int midiNote = 60;
    float ampEnv = 0.0f;
    float fltEnv = 0.0f;
};

struct TelemetrySnapshot {
    Articulation played{}, live{.5f, .5f, 0.f, 0.f};
    Capture capture{};
    bool sidechain = false;
    int patternStep = -1;
    float seqPhase = 0.f;
    double ageSeconds = 0., fundamentalHz = 0.;
    float peakL = 0.0f;
    float peakR = 0.0f;
    float limiterGrDb = 0.0f;
    float stereoCorr = 1.0f;

    float ampEnvPeak = 0.0f;
    float fltEnvPeak = 0.0f;
    float modEnvPeak = 0.0f;
    float barPhase = 0.0f;
    float effectiveF1Hz = 14000.0f;
    float effectiveF2Hz = 7600.0f;

    int activeVoices = 0;
    bool active = false;
    float sampleRate = 48000.0f;
    int oversampling = 2;

    std::array<VoiceTelemetry, kMaxVoices> voices{};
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

} // namespace tf
