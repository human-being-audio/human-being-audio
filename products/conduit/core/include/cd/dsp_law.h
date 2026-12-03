// SPDX-License-Identifier: AGPL-3.0-or-later
// Single source of truth for Conduit's analytical DSP laws shared identically by Engine and UI:
//  - 24-Band Bark critical-band edges & centers
//  - Focus bandpass & Key spectral tilt detector weighting
//  - Stereo-Azimuth Spectral Parting frequency weighting profile
//  - Exact bilinear LR4 Sub crossover & closed-form 360-degree unity-magnitude AllpassPair phase law
//  - Exact 3-Way Fuzzy STN raised-cosine soft masks (mS + mT + mN == 1.000000)
//  - Exact bilinear Master Post SVF + 1 kHz Tilt EQ transfer response
#pragma once

#include "cd/nonblocking.h"
#include "cd/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace cd::law {

inline constexpr double kPi = hba::dsp::kPi;
inline constexpr double kTwoPi = hba::dsp::kTwoPi;
inline constexpr double kTiltPivotHz = 1000.0;

// Standard 24-Band Bark critical-band edges (Hz) covering 20 Hz .. 20 kHz.
inline constexpr std::array<double, kBarkCount + 1> kBarkEdgesHz{
    20.0,   100.0,  200.0,  300.0,  400.0,  510.0,  630.0,  770.0,  920.0,  1080.0, 1270.0,  1480.0,  1720.0,
    2000.0, 2320.0, 2700.0, 3150.0, 3700.0, 4400.0, 5300.0, 6400.0, 7700.0, 9500.0, 12000.0, 20000.0,
};

inline constexpr std::array<double, kBarkCount> kBarkCentersHz{
    50.0,   150.0,  250.0,  350.0,  450.0,  570.0,  700.0,  840.0,  1000.0, 1170.0, 1370.0,  1600.0,
    1850.0, 2150.0, 2500.0, 2900.0, 3400.0, 4000.0, 4800.0, 5800.0, 7000.0, 8500.0, 10500.0, 15500.0,
};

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

inline double bilinearRatio(double hz, double cutoff, double sampleRate) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double fc = std::clamp(cutoff, 5.0, 0.48 * sr);
    const double f = std::clamp(hz, 1.0, 0.49999 * sr);
    const double g = std::tan(kPi * fc / sr);
    const double tw = std::tan(kPi * f / sr);
    return tw / std::max(g, 1.0e-12);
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

inline std::complex<double> lr4Lp(double hz, double splitHz, double sr) noexcept {
    const auto h = svfLp(hz, splitHz, hba::dsp::kButterworthQ, sr);
    return h * h;
}

inline std::complex<double> lr4Hp(double hz, double splitHz, double sr) noexcept {
    const auto h = svfHp(hz, splitHz, hba::dsp::kButterworthQ, sr);
    return h * h;
}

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
// across 44.1 / 48 / 96 / 192 kHz. Shared single source of truth between Engine and CoreTests.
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

// Exact TPT bilinear 1st-order tilt EQ pivoted at 1 kHz (0.000 dB at 1 kHz, +/-0.5*tiltDb at extremes).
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

// Exact 3-way Fuzzy STN raised-cosine soft masks (mS + mT + mN == 1.000000 identically!).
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
