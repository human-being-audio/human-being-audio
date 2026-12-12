// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "so/modulation.h"
#include "so/spectrum.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>

namespace so {

inline constexpr int kTelemetrySpecBins = 48;

struct VoiceTelemetry {
    bool active = false;
    int midiNote = 60;
    float ampEnv = 0.0f;
    float fltEnv = 0.0f;
};

struct TelemetrySnapshot : PartialFrame {
    float peakL = 0.0f;
    float peakR = 0.0f;
    float limiterGrDb = 0.0f;

    float ampEnvPeak = 0.0f;
    float fltEnvPeak = 0.0f;
    float modEnvPeak = 0.0f;
    int activeVoices = 0;
    bool active = false;
    float sampleRate = 48000.0f;
    int oversampling = 2;

    std::array<VoiceTelemetry, kMaxVoices> voices{};
    std::array<float, kTelemetrySpecBins> spectrum{};

    ModSends modSends{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModCount> modPhases{};
    std::array<float, kModCount> modValues{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    Params modulated{};
};

} // namespace so
