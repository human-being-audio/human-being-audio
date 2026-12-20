// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "hx/modulation.h"
#include "hx/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>

namespace hx {

inline constexpr int kTelemetryWavePts = 128;
inline constexpr int kTelemetrySpecBins = 48;

struct VoiceTelemetry {
    bool active = false;
    int midiNote = 60;
    float ampEnv = 0.0f;
    float fltEnv = 0.0f;
};

struct ArpReport {
    static constexpr int columns = kArpSteps;
    std::array<int, columns> pitches{};
    int length = 0;
    int step = 0;
    int column = 0;
    int beat = 0;
    int velocity = kArpUnity;
    int note = -1;
    float gate = 0.f;
    float phase = 0.f;

    int velocityAt(int i, const Params& p) const noexcept {
        if (i == column)
            return velocity;
        const int period = p.choice(ParamId::arpLength) + 1;
        const int index = (beat + i - column) % period;
        return p.choice(arpStep(index < 0 ? index + period : index));
    }
};

struct TelemetrySnapshot {
    ArpReport arp{};
    float peakL = 0.0f;
    float peakR = 0.0f;
    float limiterGrDb = 0.0f;
    float stereoCorr = 1.0f;

    float ampEnvPeak = 0.0f;
    float fltEnvPeak = 0.0f;
    float modEnvPeak = 0.0f;
    float barPhase = 0.0f;
    std::array<float, 3> beatPhases{};
    std::array<float, 128> harmonics{};

    float effectiveF1Hz = 3800.0f;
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

} // namespace hx
