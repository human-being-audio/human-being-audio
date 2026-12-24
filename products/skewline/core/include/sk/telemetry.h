// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sk/giant_fft.h"
#include "sk/modulation.h"
#include "sk/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <type_traits>

namespace sk {

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    int maxFftSize = 131072;
    bool active = false;
    bool frozen = false;
    bool transformReady = false;
    int captureSamples = 0;
    int fftSize = 0;
    int clusterCount = 0;
    float playheadNorm = 0.0f; // 0..1 playback readhead inside capture window
    float captureNorm = 0.0f;  // 0..1 write head progress
    int note = -1;
    bool noteHeld = false;
    float envLevel = 0.0f;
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
    FieldReport field{};
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>, "TelemetrySnapshot crosses a TelemetryChannel by copy");

} // namespace sk
