// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Engine telemetry snapshot published once per block to the UI through a lock-free TelemetryChannel.
#pragma once

#include "cr/crest.h"
#include "cr/modulation.h"
#include "cr/params.h"

#include <hba/dsp/bark_masking.h>
#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>
#include <type_traits>

namespace cr {

inline constexpr int kHorizonHistory = 128;

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    float bpm = 172.0f;
    bool active = false;
    int latencySamples = law::precisionLatencySamples(48000.0);

    // Live peaks & metering (linear peaks, dB for gain reductions and loudness).
    float inPeakL = 0.0f;
    float inPeakR = 0.0f;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float envLevel = 0.0f;

    // Stage 1: Dispersive Chirp crest factor reduction (dB, >= 0 means peaks reduced).
    float chirpCrestReductionDb = 0.0f;

    // Stage 2: 3-Band OTT per-band input levels (dBFS) and dynamic gain changes (dB, signed).
    std::array<float, 3> ottBandDb{-90.0f, -90.0f, -90.0f};
    std::array<float, 3> ottGainDb{0.0f, 0.0f, 0.0f};

    // Stage 3: 24-Band Bark Perceptual Masking Clipper telemetry.
    float clipShaveDb = 0.0f;
    float barkTonality = 0.0f;
    std::array<float, hba::dsp::kBarkCount> barkBandDb{};
    std::array<float, hba::dsp::kBarkCount> barkMaskDb{};
    std::array<float, hba::dsp::kBarkCount> barkHeadroomDb{}; // maskDb - residualDistortionDb (>0 = masked!)

    // Stage 4: Safety Limiter & ITU-R BS.1770-4 Loudness telemetry.
    float gainReductionDb = 0.0f;
    float autoGainDb = 0.0f;
    float momentaryLufs = -120.0f;
    float shortTermLufs = -120.0f;
    float integratedLufs = -120.0f;
    float psrDb = 0.0f; // the last 3 s' sample peak over Short-Term

    // Rolling Waveform Horizon ring (latest sample peaks at `horizonHead`, 0..kHorizonHistory-1).
    std::uint32_t horizonSeq = 0;
    int horizonHead = 0;
    std::array<float, kHorizonHistory> horizonInPeak{};
    std::array<float, kHorizonHistory> horizonChirpPeak{};
    std::array<float, kHorizonHistory> horizonOutPeak{};
    std::array<float, kHorizonHistory> horizonLufs{};

    std::array<float, kParamCount> played{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modValue{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
};

static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>, "TelemetrySnapshot crosses TelemetryChannel by copy");

} // namespace cr
