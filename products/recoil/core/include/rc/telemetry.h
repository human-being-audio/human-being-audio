// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rc/modulation.h"
#include "rc/modulators.h"
#include "rc/params.h"

#include <array>

namespace rc {

struct TelemetrySnapshot {
    static constexpr int kWaveBins = 64;

    float sampleRate = 48000.0f;
    float bpm = 140.0f;
    bool active = false;
    int note = 41;
    bool noteHeld = false;

    // Live ballistic trajectory state
    bool phraseActive = false;
    float phraseProgress = 0.0f; // [0..1] live playhead across the ballistic window
    float instHz = 11.6f;        // instantaneous trigger / fusion frequency
    float fusion = 0.0f;         // [0..1] temporal fusion intensity (0 = discrete, 1 = fused)
    float targetHz = 87.307f;    // live target fundamental frequency
    int targetHits = 0;          // solved integer boundary count N
    float landingErrMs = 0.0f;   // measured landing residual on last completed phrase
    bool capturedLive = false;   // true when rolling ring holds live transient audio
    float subCorr = 1.0f;        // live mono correlation below subSplitHz

    std::array<float, kWaveBins> hitWave{}; // downsampled latched transient envelope/waveform

    float envLevel = 0.0f;
    float duckGain = 1.0f;
    float inPeakL = 0.0f;
    float inPeakR = 0.0f;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float gainReductionDb = 0.0f;

    std::array<float, kParamCount> played{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modValue{};
    std::array<double, kModCount> modClock{};
};

} // namespace rc
