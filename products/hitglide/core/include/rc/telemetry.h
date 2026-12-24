// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "rc/modulation.h"
#include "rc/modulators.h"
#include "rc/params.h"

#include <array>

namespace rc {

// The last hit a phrase fired: how many since a reset, its sample in the block, its level in Ballistic Dynamics'
// contour and the note it was fired towards.
struct PhraseHit {
    int count = 0;
    double offset = 0.0;
    float gain = 1.0f;
    float note = 41.0f;
};

struct TelemetrySnapshot {
    static constexpr int kWaveBins = 64;

    float sampleRate = 48000.0f;
    float bpm = 140.0f;
    bool active = false;
    int note = 41;
    bool noteHeld = false;

    // Live ballistic trajectory state
    bool phraseActive = false;
    float phraseProgress = 0.0f;  // [0..1] live playhead across the ballistic window
    float instHz = 11.6f;         // instantaneous trigger / fusion frequency
    float fusion = 0.0f;          // [0..1] temporal fusion intensity (0 = discrete, 1 = fused)
    float targetHz = 87.307f;     // live target fundamental frequency
    float landingErrMs = 0.0f;    // measured landing residual on last completed phrase
    bool capturedLive = false;    // true when rolling ring holds live transient audio
    bool hasUserSample = false;   // true when a dropped/loaded user sample is active in SampleExchange
    int activeSourceKind = 0;     // 0 = Internal Kit, 1 = Live Capture, 2 = User Sample
    int activeHitSlot = 0;        // 0..3 index into rolling 4-hit capture history
    int lockedHitSlot = -1;       // -1 = follow newest onset, 0..3 = user-locked history slot
    int hitSlotCount = 0;         // 0..4 number of captured hits available in rolling history
    float subCorr = 1.0f;         // live mono correlation below subSplitHz
    float detectorEnvDb = -60.0f; // band-filtered onset detector peak level in dBFS

    PhraseHit phraseHit{};

    std::array<float, 4> hitSlotPeaks{};    // relative peak energy of last 4 captured hits
    std::array<float, 8> imprint{};         // 8-band spectral imprint of active transient
    std::array<float, kWaveBins> hitWave{}; // downsampled active transient envelope/waveform

    float envLevel = 0.0f;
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
