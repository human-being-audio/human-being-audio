// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the engine shows the editor each block, through a lock-free channel: the voices' playheads in the source,
// the loop window as played, the converter's steps before and after its output filter, the filter as set, the
// output's spectrum and stereo field, the meters and the modulators.
#pragma once

#include "vn/modulation.h"
#include "vn/params.h"
#include "vn/stretch_law.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cmath>
#include <cstdint>

namespace vn {

inline constexpr int kTelemetryWavePts = 128;
inline constexpr int kTelemetrySpecBins = 48;
inline constexpr int kTelemetryDacPts = 96;

// Where the output spectrum's band `band` is centred: 24 Hz to 18 kHz in equal steps of pitch, so a band runs from
// band - 0.5 to band + 0.5.
inline double spectrumBandHz(double band) noexcept {
    return 24.0 * std::pow(750.0, band / static_cast<double>(kTelemetrySpecBins - 1));
}

struct VoiceTelemetry {
    bool active = false;
    int midiNote = 60;
    float ampEnv = 0.0f;
    float playhead = 0.0f;    // where the voice reads, as a fraction of the source
    float windowStart = 0.0f; // its loop window as played, fractions of the source
    float windowEnd = 1.0f;
    float frame = 0.0f; // Wavescan: the frame it plays (0..1)
    int slice = -1;     // Slice: the slice it plays
    int source = 0;     // the source it reads (a voice keeps its own when the source changes under it)
};

struct GrainMark {
    float at = 0.0f, seconds = 0.0f, level = 0.0f, age = 0.0f;
    int taper = 0, tap = 0;
};

struct TelemetrySnapshot {
    float peakL = 0.0f;
    float peakR = 0.0f;
    float limiterGrDb = 0.0f;
    float stereoCorr = 1.0f;
    float ampEnvPeak = 0.0f;
    float fltEnvPeak = 0.0f;

    // What the lead voice's filter frequency was scaled by (keytrack, envelope, velocity), so the editor draws the
    // filter the voice plays.
    float zScale = 1.0f;

    int activeVoices = 0;
    bool active = false;
    float sampleRate = 48000.0f;
    float filterRate = 96000.0f; // the rate the voices run at (the host's times the oversampling)
    int oversampling = 2;
    std::uint32_t userGeneration = 0; // changes when a new sample is loaded

    std::array<VoiceTelemetry, kMaxVoices> voices{};
    // The newest voice: the slice it plays (-1 when none sounds, or not in Slice mode) and, in Stretch and Beats,
    // its grains: where each reads, as a fraction of the source (-1 when the slot is free), and its window's level.
    float bpm = 120.0f; // the tempo the engine plays to (the host's, else 120)
    int leadVoice = -1;
    int leadSlice = -1;
    std::array<float, stretch::kGrainSlots> grainAt{};
    std::array<float, stretch::kGrainSlots> grainLevel{};
    SampleEngine leadEngine = SampleEngine::classic;
    double leadPitch = 1.0;
    double leadRate = 48000.0; // the converter rate actually heard, including glide and Drift
    bool leadReverse = false, leadLoop = false, leadPingPong = false;
    int grainCount = 0;
    std::array<GrainMark, 64> grains{};
    std::array<float, 8> tapShare{};
    std::array<float, 48> spectralLevel{};
    // The lead voice's converter: each tick as held (stairs) and after the output filter, at the voices' rate.
    std::array<float, kTelemetryDacPts> dacSteps{};
    std::array<float, kTelemetryDacPts> dacSmooth{};
    std::array<float, kTelemetryWavePts> outWaveL{};
    std::array<float, kTelemetryWavePts> outWaveR{};
    std::array<float, kTelemetrySpecBins> spectrum{};

    std::array<float, kModSourceCount> source{};
    std::array<float, kModCount> modPhases{};
    std::array<float, kModCount> modValues{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    Params modulated{};
};

} // namespace vn
