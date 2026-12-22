// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Real-time lock-free telemetry snapshot pushed from Engine to UI for the 3D Acoustic Resonance Chamber,
// 16-mode modal energy bars, Chladni nodal field, Formant Skirt spectrum, stereo bloom vectorscope, and honest meters.
#pragma once

#include "vt/modulation.h"
#include "vt/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cmath>
#include <cstdint>

namespace vt {

inline constexpr int kTelemetryStringPts = 64;
inline constexpr int kTelemetryWavePts = 128;
inline constexpr int kTelemetrySpecBins = 48;

// Where the output spectrum's band `band` is centred: 24 Hz to 18 kHz in equal steps of pitch, so a band runs from
// band - 0.5 to band + 0.5.
inline double spectrumBandHz(double band) noexcept {
    return 24.0 * std::pow(750.0, band / static_cast<double>(kTelemetrySpecBins - 1));
}

struct VoiceTelemetry {
    bool active = false;
    int midiNote = 60;
    float ampEnv = 0.0f;
};

struct TelemetrySnapshot {
    float peakL = 0.0f;
    float peakR = 0.0f;
    float limiterGrDb = 0.0f;
    float stereoCorr = 1.0f;

    float ampEnvPeak = 0.0f;
    float modEnvPeak = 0.0f;
    float exciterActivity = 0.0f;
    float wgEnergy = 0.0f;
    float bodyEnergy = 0.0f;

    float effectivePos = 0.28f;
    float effectiveForce = 0.72f;
    float effectiveDispersion = 0.22f;
    float effectiveMorph = 0.0f;
    float effectiveVowel = 0.35f;
    float effectiveShiftSt = 0.0f;
    float effectiveSkirt = 0.48f;
    float effectiveFiltHz = 8500.0f;
    float effectiveFiltRes = 0.20f;
    float effectiveBodyMorph = 0.25f;
    float effectiveBodyInharm = 0.0f;
    float effectiveNoteHz = 261.63f;

    int activeVoices = 0;
    bool active = false;
    float sampleRate = 48000.0f;
    int oversampling = 2;

    float freeEgPhase = 0.0f;
    std::array<float, kFreeEgCount> freeEgValues{};

    std::array<VoiceTelemetry, kMaxVoices> voices{};
    std::array<float, kModalCount> modalEnergies{};
    std::array<float, kTelemetryStringPts> stringWave{};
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

} // namespace vt
