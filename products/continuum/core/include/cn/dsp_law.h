// SPDX-License-Identifier: AGPL-3.0-or-later
// Exact analytical DSP transfer & curve laws shared by Continuum's engine, studio kit graphs,
// and empirical probe truth tests (precision.md: one formula, two readers).
#pragma once

#include "cn/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace cn::law {

inline constexpr double kPi = hba::dsp::kPi;
inline constexpr double kTwoPi = hba::dsp::kTwoPi;
inline constexpr double kTiltPivotHz = 1000.0;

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

inline double bilinearRatio(double hz, double cutoff, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double nyq = 0.499999 * sr;
    const double fc = std::clamp(cutoff, 1.0e-3, 0.49 * sr);
    return std::tan(kPi * std::min(hz, nyq) / sr) / std::tan(kPi * fc / sr);
}

inline std::complex<double> svfLp(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return 1.0 / (s * s + k * s + 1.0);
}

inline std::complex<double> svfHp(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (s * s) / (s * s + k * s + 1.0);
}

inline std::complex<double> svfBp(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (k * s) / (s * s + k * s + 1.0);
}

inline std::complex<double> svfNotch(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (s * s + 1.0) / (s * s + k * s + 1.0);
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

// Exact TPT bilinear 1st-order tilt EQ pivoted at kTiltPivotHz (0.000 dB at 1 kHz, +/-0.5*tiltDb at extremes).
struct TiltCoefs {
    double g = 0.0;
    double lowGain = 1.0;
    double highGain = 1.0;

    static TiltCoefs make(double tiltDb, double sampleRate) noexcept HBA_NONBLOCKING {
        const double sr = std::max(sampleRate, 8000.0);
        const double db = std::clamp(tiltDb, -12.0, 12.0);
        const double a = hba::dsp::dbToGain(0.5 * db);
        const double gPivot = std::tan(kPi * std::min(kTiltPivotHz, 0.45 * sr) / sr);
        const double gEff = gPivot * std::max(a, 1.0e-6);
        TiltCoefs out{};
        out.g = gEff / (1.0 + gEff);
        out.lowGain = 1.0 / std::max(a, 1.0e-6);
        out.highGain = a;
        return out;
    }
};

struct TiltState {
    double s = 0.0;

    void reset() noexcept HBA_NONBLOCKING { s = 0.0; }

    double process(const TiltCoefs& c, double x) noexcept HBA_NONBLOCKING {
        const double v = (x - s) * c.g;
        const double lp = v + s;
        s = lp + v;
        const double hp = x - lp;
        return c.lowGain * lp + c.highGain * hp;
    }
};

inline std::complex<double> tiltResponse(double hz, double tiltDb, double sr) noexcept {
    const double db = std::clamp(tiltDb, -12.0, 12.0);
    const double a = hba::dsp::dbToGain(0.5 * db);
    const double r = bilinearRatio(hz, std::min(kTiltPivotHz, 0.45 * std::max(sr, 8000.0)), sr);
    const std::complex<double> s(0.0, r);
    return (1.0 + a * s) / (a + s);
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
