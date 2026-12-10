// SPDX-License-Identifier: AGPL-3.0-or-later
// Single source of truth for Remanence's tape head physics, 4-head tap patterns,
// equal-power mix law, and analytical tone/B-H curves shared by the engine, GPU UI, and truth tests.
#pragma once

#include "rm/params.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>
#include <hba/dsp/wdf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>

namespace rm {

inline constexpr double kMaxDelayMs = 4200.0;

inline constexpr hba::dsp::wdf::TapeFormulation wdfFormulation(TapeFormulation f) noexcept HBA_NONBLOCKING {
    return static_cast<hba::dsp::wdf::TapeFormulation>(static_cast<int>(f));
}

// Physical head-bump peak frequency (Hz) and gap-loss baseline cutoff (Hz) by tape transport speed.
inline constexpr double headBumpHz(TapeSpeed speed) noexcept HBA_NONBLOCKING {
    switch (speed) {
    case TapeSpeed::ips375:
        return 55.0;
    case TapeSpeed::ips75:
        return 76.0;
    case TapeSpeed::ips15:
        return 108.0;
    case TapeSpeed::ips30:
        return 148.0;
    }
    return 108.0;
}

inline constexpr double gapLossMinHz(TapeSpeed speed) noexcept HBA_NONBLOCKING {
    switch (speed) {
    case TapeSpeed::ips375:
        return 1800.0;
    case TapeSpeed::ips75:
        return 3200.0;
    case TapeSpeed::ips15:
        return 5200.0;
    case TapeSpeed::ips30:
        return 7600.0;
    }
    return 5200.0;
}

// Effective gap-loss lowpass cutoff (Hz) from speed, gapLoss [0..1], and wear [0..1].
inline double effectiveGapCutoffHz(TapeSpeed speed, double gapLoss01, double wear01) noexcept HBA_NONBLOCKING {
    const double g = std::clamp(std::isfinite(gapLoss01) ? gapLoss01 : 0.0, 0.0, 1.0);
    const double w = std::clamp(std::isfinite(wear01) ? wear01 : 0.0, 0.0, 1.0);
    const double eff = std::clamp(g + 0.35 * w, 0.0, 1.0);
    const double lo = gapLossMinHz(speed);
    const double hi = 19500.0;
    return hi * std::pow(lo / hi, eff);
}

// Head-bump peaking bell gain (dB) from headBump [0..1].
inline double headBumpGainDb(double headBump01) noexcept HBA_NONBLOCKING {
    const double b = std::clamp(std::isfinite(headBump01) ? headBump01 : 0.0, 0.0, 1.0);
    return 7.5 * b;
}

// 4-head tap spacing ratios relative to base head1Time for each musical HeadPattern.
inline constexpr std::array<std::array<double, kHeadCount>, 6> kHeadPatternRatios{{
    {1.000, 2.000, 3.000, 4.000},             // 1/4 (even quarter cascade)
    {0.750, 1.500, 2.250, 3.000},             // Dotted
    {2.0 / 3.0, 4.0 / 3.0, 2.000, 8.0 / 3.0}, // Triplet (exact 2:3 ratio)
    {0.382, 0.618, 1.000, 1.618},             // Golden (phi spacing — zero comb clustering)
    {0.250, 0.500, 1.000, 1.500},             // Cascade (doubling dub throw)
    {0.500, 0.875, 1.250, 1.750},             // Wide rhythmic polyrhythm
}};

// Stereo pan offsets [-1..+1] for the 4 playback heads (scaled by `width`).
inline constexpr std::array<double, kHeadCount> kHeadBasePans{-0.75, 0.65, -0.45, 0.85};

inline const std::array<double, kHeadCount>& headRatios(HeadPattern pat) noexcept HBA_NONBLOCKING {
    const auto idx = static_cast<std::size_t>(std::clamp(static_cast<int>(pat), 0, 5));
    return kHeadPatternRatios[idx];
}

// Effective base tap time (ms), honoring Tempo Sync (`headSync`/`headBeats`) and clamping to [20, 2000] ms.
inline double effectiveBaseTapMs(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
    if (!p.flag(ParamId::headSync))
        return std::clamp(static_cast<double>(p[ParamId::head1Time]), 20.0, 2000.0);
    const double safeBpm = std::isfinite(bpm) ? std::clamp(bpm, 20.0, 400.0) : 120.0;
    const auto idx = static_cast<std::size_t>(p.choice(ParamId::headBeats));
    const double ms = choices::headBeatQuarters[idx] * (60000.0 / safeBpm);
    return std::clamp(ms, 20.0, 2000.0);
}

// Exact 4 head delay times (ms) clamped cleanly inside the ring buffer.
inline std::array<double, kHeadCount> headDelayTimesMs(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
    const double baseMs = effectiveBaseTapMs(p, bpm);
    const auto& ratios = headRatios(static_cast<HeadPattern>(p.choice(ParamId::headPattern)));
    std::array<double, kHeadCount> out{};
    for (std::size_t i = 0; i < kHeadCount; ++i)
        out[i] = std::clamp(baseMs * ratios[i], 10.0, kMaxDelayMs - 60.0);
    return out;
}

// Equal-power dry/wet mix law: exact 1/0 at mix=0, exact 0/1 at mix=1, zero mid-mix dip.
inline std::pair<double, double> mixGains(double mix) noexcept HBA_NONBLOCKING {
    const double m = std::isfinite(mix) ? std::clamp(mix, 0.0, 1.0) : 0.36;
    const double angle = 0.5 * hba::dsp::kPi * m;
    return {std::cos(angle), std::sin(angle)};
}

// Map normalized Drive [0..1] to WDF tape excitation drive [0.35..3.8].
inline double tapeExcitationDrive(double drive01) noexcept HBA_NONBLOCKING {
    const double d = std::isfinite(drive01) ? std::clamp(drive01, 0.0, 1.0) : 0.38;
    return 0.35 + 3.45 * d * (0.65 + 0.35 * d);
}

// Exact analytical magnitude (linear) of Remanence's wet tone chain (Head-Bump peak + Gap-Loss 12 dB LP + 1 kHz Tilt)
// so the Tone/Tape EQ display matches the engine within 0.05 dB across 20 Hz..20 kHz.
inline double tapeToneMagnitude(double hz, TapeSpeed speed, double headBump01, double gapLoss01, double wear01,
                                double tiltDb, double sampleRate) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double f = std::clamp(hz, 5.0, 0.499 * sr);
    const double bumpDb = headBumpGainDb(headBump01);
    double mag = 1.0;
    if (bumpDb > 1.0e-4) {
        const auto peak = hba::dsp::BiquadCoefs::peak(headBumpHz(speed), 1.35, bumpDb, sr);
        const double w = hba::dsp::kTwoPi * f / sr;
        const std::complex<double> zInv(std::cos(w), -std::sin(w));
        const std::complex<double> zInv2 = zInv * zInv;
        const std::complex<double> H =
            (peak.b0 + peak.b1 * zInv + peak.b2 * zInv2) / (1.0 + peak.a1 * zInv + peak.a2 * zInv2);
        mag *= std::abs(H);
    }
    const double gapHz = effectiveGapCutoffHz(speed, gapLoss01, wear01);
    mag *= std::abs(hba::dsp::response::svfLp(f, gapHz, 0.7071067811865475, sr));
    mag *= std::abs(hba::dsp::response::tiltResponse(f, std::clamp(tiltDb, -12.0, 12.0), sr));
    return mag;
}

// Analytical steady-state B-H hysteresis loop sample points for the Stage visualization
// (runs the exact same hba::dsp::wdf::JilesAthertonCore equation as the audio engine).
template <std::size_t N>
inline void computeBhLoop(TapeFormulation formulation, double drive01, double biasNorm, std::array<float, N>& outH,
                          std::array<float, N>& outM) noexcept {
    hba::dsp::wdf::JilesAthertonCore core;
    core.setParams(hba::dsp::wdf::formulationParams(wdfFormulation(formulation)));
    core.reset();
    const double hAmp = std::max(0.35, tapeExcitationDrive(drive01) * 0.95);
    const double dcBias = std::clamp(biasNorm, -1.0, 1.0) * 0.45;
    // Settle 1 full cycle first so the plotted loop is the exact closed minor/major hysteresis loop.
    for (std::size_t i = 0; i < N; ++i) {
        const double ph = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(N);
        (void)core.step(hAmp * std::sin(ph) + dcBias);
    }
    for (std::size_t i = 0; i < N; ++i) {
        const double ph = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(N);
        const double h = hAmp * std::sin(ph) + dcBias;
        const double m = core.step(h);
        outH[i] = static_cast<float>(h / std::max(hAmp + std::abs(dcBias), 1.0));
        outM[i] = static_cast<float>(m);
    }
}

} // namespace rm
