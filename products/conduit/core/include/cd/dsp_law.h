// SPDX-License-Identifier: AGPL-3.0-or-later
// Single source of truth for Conduit's analytical DSP laws, shared identically by the Engine and the UI.
#pragma once

#include "cd/nonblocking.h"
#include "cd/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace cd::law {

inline constexpr double kPi = hba::dsp::kPi;
inline constexpr double kTwoPi = hba::dsp::kTwoPi;
inline constexpr double kTiltPivotHz = 1000.0;

using hba::dsp::kBarkCentersHz;
using hba::dsp::kBarkEdgesHz;

inline double clampFilterHz(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    return std::clamp(hz, 25.0, std::min(20000.0, 0.44 * sr));
}

inline double clampSubFreqHz(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    return std::clamp(hz, 40.0, std::min(200.0, 0.25 * sr));
}

inline double clampFocusLowHz(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    return std::clamp(hz, 20.0, std::min(2000.0, 0.35 * sr));
}

inline double clampFocusHighHz(double lowHz, double highHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double maxHz = std::min(20000.0, 0.45 * sr);
    return std::clamp(std::max(highHz, lowHz * 1.45), 400.0, maxHz);
}

inline double filterQFromRes(double res01) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res01, 0.0, 0.90);
    return 0.7071067811865475 + 9.0 * r * r;
}

using hba::dsp::response::bilinearRatio;
using hba::dsp::response::lr4Hp;
using hba::dsp::response::lr4Lp;
using hba::dsp::response::svfBp;
using hba::dsp::response::svfHp;
using hba::dsp::response::svfLp;
using hba::dsp::response::svfNotch;
using hba::dsp::response::TiltCoefs;
using hba::dsp::response::tiltResponse;
using hba::dsp::response::TiltState;

inline double lr4LowpassMag(double hz, double splitHz, double sr) noexcept {
    return std::abs(lr4Lp(hz, clampSubFreqHz(splitHz, sr), sr));
}

inline double lr4HighpassMag(double hz, double splitHz, double sr) noexcept {
    return std::abs(lr4Hp(hz, clampSubFreqHz(splitHz, sr), sr));
}

// Smooth frequency focus mask [0, 1] + spectral tilt gain for the 24-Band Acoustic Force-Field.
inline double focusBandMask(double hz, double lowHz, double highHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double f = std::max(hz, 1.0);
    const double lo = clampFocusLowHz(lowHz, sampleRate);
    const double hi = clampFocusHighHz(lo, highHz, sampleRate);
    // Smooth 2nd-order Butterworth-like magnitude envelope in frequency domain (12 dB/oct rolloff outside focus).
    const double rLo = f / lo;
    const double rHi = f / hi;
    const double hp = (rLo * rLo) / (1.0 + rLo * rLo);
    const double lp = 1.0 / (1.0 + rHi * rHi);
    return std::clamp(hp * lp, 0.0, 1.0);
}

inline double keyTiltGain(double hz, double tiltDbPerOct) noexcept HBA_NONBLOCKING {
    const double oct = std::log2(std::max(hz, 20.0) / 1000.0);
    const double db = std::clamp(oct * std::clamp(tiltDbPerOct, -6.0, 6.0) * 0.5, -15.0, 15.0);
    return hba::dsp::dbToGain(db);
}

// Smooth high-pass parting floor mask (keeps sub & low-mids mono-safe below partFreqHz).
inline double partingFreqMask(double hz, double partFloorHz) noexcept HBA_NONBLOCKING {
    const double f = std::max(hz, 1.0);
    const double fc = std::clamp(partFloorHz, 120.0, 4000.0);
    const double r = f / fc;
    const double r4 = (r * r) * (r * r);
    return std::clamp(r4 / (1.0 + r4), 0.0, 1.0);
}

inline double partingSlopeWeight(double barkNorm01, double partSlope01) noexcept HBA_NONBLOCKING {
    const double bn = std::clamp(barkNorm01, 0.0, 1.0);
    const double sl = std::clamp(partSlope01, 0.0, 1.0);
    return std::clamp(1.0 + (sl - 0.5) * 0.7 * (bn - 0.5), 0.35, 1.5);
}

// 4+4 Orchard/Bedrosian Elliptic Bilinear Hilbert Allpass Pole Frequencies (Hz)
// Covers 20..400 Hz with < 0.11 deg quadrature error and exact unity magnitude |H| == 1.000000
// across 44.1 / 48 / 96 / 192 kHz.
inline constexpr std::array<double, 4> kHilbertPolesI{435.6621, 119.3476, 36.8795, 5.5492};
inline constexpr std::array<double, 4> kHilbertPolesQ{1441.6509, 216.9227, 67.0311, 18.3629};

inline std::complex<double> hilbertBranchResponse(double hz, const std::array<double, 4>& polesHz,
                                                  double sampleRate) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double w = kTwoPi * std::clamp(hz, 1.0, 0.49 * sr) / sr;
    const std::complex<double> zInv = std::polar(1.0, -w);
    std::complex<double> h(1.0, 0.0);
    for (double fp : polesHz) {
        const double g = std::tan(kPi * std::min(fp, 0.45 * sr) / sr);
        const double a = (1.0 - g) / (1.0 + g);
        h *= (-a + zInv) / (1.0 - a * zInv);
    }
    return h;
}

inline double hilbertQuadratureErrorDeg(double hz, double sampleRate) noexcept {
    const auto hI = hilbertBranchResponse(hz, kHilbertPolesI, sampleRate);
    const auto hQ = hilbertBranchResponse(hz, kHilbertPolesQ, sampleRate);
    double diff = std::arg(hQ / hI) * (180.0 / kPi);
    while (diff > 180.0)
        diff -= 360.0;
    while (diff < -180.0)
        diff += 360.0;
    return diff - 90.0;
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

// Exact 3-way Fuzzy STN raised-cosine soft masks.
inline std::array<float, 3> stnFuzzyMasks(float mH, float mV, float focus01) noexcept HBA_NONBLOCKING {
    const float eps = 1.0e-12f;
    const float denom = mH + mV + eps;
    const float rS = mH / denom;
    const float rT = mV / denom;
    const float f = std::clamp(focus01, 0.0f, 1.0f);
    const float beta1 = 0.62f + 0.14f * f;
    const float beta2 = 0.84f + 0.08f * f;
    const float span = std::max(beta2 - beta1, 0.04f);

    const auto raisedCos = [&](float r) noexcept HBA_NONBLOCKING -> float {
        if (r <= beta1)
            return 0.0f;
        if (r >= beta2)
            return 1.0f;
        const float u = (r - beta1) / span;
        return 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * u);
    };

    float mS = raisedCos(rS);
    float mT = raisedCos(rT);
    const float stSum = mS + mT;
    if (stSum > 1.0f) {
        const float inv = 1.0f / stSum;
        mS *= inv;
        mT *= inv;
    }
    const float mN = std::max(0.0f, 1.0f - mS - mT);
    return {mS, mT, mN};
}

} // namespace cd::law
