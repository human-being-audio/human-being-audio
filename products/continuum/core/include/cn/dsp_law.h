// SPDX-License-Identifier: AGPL-3.0-or-later
// Exact analytical DSP transfer & curve laws shared by Continuum's engine, studio kit graphs,
// and empirical probe truth tests (precision.md: one formula, two readers).
#pragma once

#include "cn/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace cn::law {

inline constexpr double kPi = hba::dsp::kPi;
inline constexpr double kTwoPi = hba::dsp::kTwoPi;

// The SVF and tilt prototypes its filters play (hba/dsp/svf_response.h).
using hba::dsp::response::bilinearRatio;
using hba::dsp::response::kTiltPivotHz;
using hba::dsp::response::svfBp;
using hba::dsp::response::svfHp;
using hba::dsp::response::svfLp;
using hba::dsp::response::svfNotch;
using hba::dsp::response::TiltCoefs;
using hba::dsp::response::tiltResponse;
using hba::dsp::response::TiltState;

inline double clampSubSplitHz(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    return std::clamp(hz, 40.0, std::min(200.0, 0.40 * sr));
}

inline double clampFilterHz(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    return std::clamp(hz, 30.0, std::min(18000.0, 0.45 * sr));
}

inline double filterQFromRes(double res01) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res01, 0.0, 0.90);
    return hba::dsp::kButterworthQ + 9.2 * r * r;
}

// Exact bilinear LR4 lowpass / highpass responses matching hba::dsp::Lr4Split.
inline double lr4LowpassMag(double hz, double splitHz, double sr) noexcept {
    const double fc = clampSubSplitHz(splitHz, sr);
    const auto h = svfLp(hz, fc, hba::dsp::kButterworthQ, sr);
    return std::abs(h * h);
}

inline double lr4HighpassMag(double hz, double splitHz, double sr) noexcept {
    const double fc = clampSubSplitHz(splitHz, sr);
    const auto h = svfHp(hz, fc, hba::dsp::kButterworthQ, sr);
    return std::abs(h * h);
}

inline std::complex<double> postFilterResponse(double hz, FilterMode mode, double cutoffHz, double res01,
                                               double sampleRate) noexcept {
    const double fc = clampFilterHz(cutoffHz, sampleRate);
    const double q = filterQFromRes(res01);
    switch (mode) {
    case FilterMode::lowpass:
        return svfLp(hz, fc, q, sampleRate);
    case FilterMode::bandpass:
        return svfBp(hz, fc, q, sampleRate);
    case FilterMode::highpass:
        return svfHp(hz, fc, q, sampleRate);
    case FilterMode::notch:
        return svfNotch(hz, fc, q, sampleRate);
    }
    return {1.0, 0.0};
}

inline double postChainMagDb(double hz, FilterMode mode, double cutoffHz, double res01, double tiltDb,
                             double sampleRate) noexcept {
    const auto h = postFilterResponse(hz, mode, cutoffHz, res01, sampleRate) * tiltResponse(hz, tiltDb, sampleRate);
    return 20.0 * std::log10(std::max(std::abs(h), 1.0e-6));
}

// Analytical group-delay curve preview (in milliseconds) for the Sculpt deck graph.
// Matches the frequency-slope component of GiantFftSculptor exactly.
inline double sculptFrequencyDelayMs(double hz, SculptMode mode, double delayWarp, double echoRate, double sculptSpread,
                                     double phraseMs) noexcept {
    const double safeHz = std::clamp(hz, 20.0, 20000.0);
    const double logNorm =
        std::clamp((std::log2(safeHz) - std::log2(40.0)) / (std::log2(16000.0) - std::log2(40.0)), 0.0, 1.0);
    const double warp = std::clamp(delayWarp, -1.0, 1.0);
    const double spread = std::clamp(sculptSpread, 0.0, 1.0);
    switch (mode) {
    case SculptMode::groupDelay: {
        const double maxShiftMs = 0.28 * phraseMs;
        const double slope = (2.0 * logNorm - 1.0) * (0.25 + 0.75 * spread);
        return warp * maxShiftMs * slope;
    }
    case SculptMode::palindrome: {
        const double depth = std::abs(warp);
        return (warp >= 0.0 ? 1.0 : -1.0) * depth * 0.18 * phraseMs * (logNorm - 0.5) * spread;
    }
    case SculptMode::spectralEcho: {
        const double div = std::clamp(echoRate, 1.0, 16.0);
        const double echoDelayMs = phraseMs / div;
        const double phase = kTwoPi * logNorm * (1.0 + 3.0 * spread);
        return std::abs(warp) * 0.5 * echoDelayMs * std::cos(phase);
    }
    case SculptMode::phaseCloud: {
        const double depth = std::abs(warp);
        const double wave = std::sin(kTwoPi * logNorm * (2.0 + 10.0 * spread));
        return depth * 0.20 * phraseMs * wave;
    }
    }
    return 0.0;
}

} // namespace cn::law
