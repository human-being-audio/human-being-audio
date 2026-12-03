// SPDX-License-Identifier: AGPL-3.0-or-later
// Exact analytical DSP transfer & curve laws shared by Bench's engine, studio kit graphs,
// and empirical probe truth tests (precision.md: one formula, two readers).
#pragma once

#include "bn/lut_adaa.h"
#include "bn/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace bn::law {

inline constexpr double kPi = hba::dsp::kPi;
inline constexpr double kTwoPi = hba::dsp::kTwoPi;
inline constexpr double kTiltPivotHz = 1000.0;

inline double clampSplitLowHz(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    return std::clamp(hz, 40.0, std::min(800.0, 0.35 * sr));
}

inline double clampSplitHighHz(double lowHz, double highHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double lo = clampSplitLowHz(lowHz, sr);
    const double minHi = std::max(800.0, lo * 1.4);
    const double maxHi = std::min(12000.0, 0.44 * sr);
    return std::clamp(highHz, std::min(minHi, maxHi), maxHi);
}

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

inline std::complex<double> svfAllpass(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (s * s - k * s + 1.0) / (s * s + k * s + 1.0);
}

// Exact bilinear LR4 lowpass / highpass responses matching hba::dsp::Lr4Split.
inline std::complex<double> lr4Lp(double hz, double splitHz, double sr) noexcept {
    const auto h = svfLp(hz, splitHz, hba::dsp::kButterworthQ, sr);
    return h * h;
}

inline std::complex<double> lr4Hp(double hz, double splitHz, double sr) noexcept {
    const auto h = svfHp(hz, splitHz, hba::dsp::kButterworthQ, sr);
    return h * h;
}

inline double lr4LowpassMag(double hz, double splitHz, double sr) noexcept {
    return std::abs(lr4Lp(hz, clampSubSplitHz(splitHz, sr), sr));
}

inline double lr4HighpassMag(double hz, double splitHz, double sr) noexcept {
    return std::abs(lr4Hp(hz, clampSubSplitHz(splitHz, sr), sr));
}

// Exact bilinear ThreeBandSplit band transfer functions matching hba::dsp::ThreeBandSplit:
//   Low(s)  = AP_hi(s) * LP_lo^2(s)
//   Mid(s)  = LP_hi^2(s) * HP_lo^2(s)
//   High(s) = HP_hi^2(s) * HP_lo^2(s)
//   Low + Mid + High == AP_hi(s) * AP_lo(s), exact |sum| == 1.000000 everywhere.
inline std::array<std::complex<double>, 3> threeBandResponses(double hz, double lowHz, double highHz,
                                                              double sr) noexcept {
    const double fLo = clampSplitLowHz(lowHz, sr);
    const double fHi = clampSplitHighHz(fLo, highHz, sr);
    const auto lpLo = lr4Lp(hz, fLo, sr);
    const auto hpLo = lr4Hp(hz, fLo, sr);
    const auto lpHi = lr4Lp(hz, fHi, sr);
    const auto hpHi = lr4Hp(hz, fHi, sr);
    const auto apHi = svfAllpass(hz, fHi, hba::dsp::kButterworthQ, sr);
    return {apHi * lpLo, lpHi * hpLo, hpHi * hpLo};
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

// Shared Z-Plane 7-stage (14-pole) morphing biquad bank parameters (used by both engine and UI graph).
struct ZPlaneStage {
    double hz = 500.0;
    double q = 2.0;
    double gainDb = 0.0;
};

inline constexpr std::array<std::array<ZPlaneStage, 7>, 4> kZPlaneSnapshots{{
    // Snapshot 0: Neuro Vowel "AA -> EE" resonant crest
    {{{95.0, 1.4, 3.0},
      {320.0, 4.2, 8.5},
      {780.0, 5.5, -9.0},
      {1280.0, 6.2, 11.0},
      {2450.0, 5.0, -7.5},
      {3900.0, 4.8, 8.0},
      {7600.0, 2.2, -5.0}}},
    // Snapshot 1: Hollow Phasing Notch-Peak Comb
    {{{140.0, 1.8, -4.5},
      {480.0, 6.5, 11.5},
      {1020.0, 7.2, -13.0},
      {1950.0, 6.0, 10.5},
      {3200.0, 6.8, -11.0},
      {5100.0, 5.2, 9.5},
      {9200.0, 2.4, -3.5}}},
    // Snapshot 2: Talking Acid "OO -> UW" Low-Mid Growl
    {{{110.0, 2.0, 5.5},
      {270.0, 5.8, 12.0},
      {640.0, 6.8, 9.0},
      {1180.0, 7.5, -14.0},
      {2150.0, 5.5, -9.0},
      {3350.0, 5.2, 7.5},
      {6400.0, 2.6, -7.0}}},
    // Snapshot 3: Glassy Cyber Formant Edge
    {{{160.0, 1.6, -3.0},
      {560.0, 4.5, -8.5},
      {1380.0, 7.4, 12.5},
      {2680.0, 7.8, -12.0},
      {4200.0, 6.4, 11.5},
      {6800.0, 5.0, 8.5},
      {11000.0, 2.5, -4.0}}},
}};

inline std::array<ZPlaneStage, 7> zPlaneMorph(double morph01, double shift01, double res01,
                                              double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double m = std::clamp(morph01, 0.0, 1.0) * 3.0;
    const int idx0 = std::min(static_cast<int>(m), 2);
    const int idx1 = idx0 + 1;
    const double frac = m - static_cast<double>(idx0);
    const double shiftMul = std::exp2((std::clamp(shift01, 0.0, 1.0) - 0.5) * 3.0); // +/-1.5 oct
    const double resScale = 0.45 + 1.35 * std::clamp(res01, 0.0, 1.0);

    std::array<ZPlaneStage, 7> out{};
    for (std::size_t i = 0; i < 7; ++i) {
        const auto& a = kZPlaneSnapshots[static_cast<std::size_t>(idx0)][i];
        const auto& b = kZPlaneSnapshots[static_cast<std::size_t>(idx1)][i];
        // Log-polar pole interpolation prevents Q/frequency collapse at the morph midpoint.
        const double hz = std::exp(std::log(a.hz) * (1.0 - frac) + std::log(b.hz) * frac) * shiftMul;
        const double q = std::exp(std::log(a.q) * (1.0 - frac) + std::log(b.q) * frac) * resScale;
        const double gainDb = (a.gainDb * (1.0 - frac) + b.gainDb * frac) * (0.45 + 0.75 * std::clamp(res01, 0.0, 1.0));
        out[i] = {std::clamp(hz, 35.0, 0.42 * sr), std::clamp(q, 0.65, 16.0), std::clamp(gainDb, -16.0, 15.0)};
    }
    return out;
}

// Exact digital biquad peak transfer response matching hba::dsp::BiquadCoefs::peak.
inline std::complex<double> peakingResponse(double hz, double centerHz, double q, double gainDb, double sr) noexcept {
    const double safeSr = std::max(sr, 8000.0);
    const double w0 = kTwoPi * std::clamp(centerHz, 10.0, 0.45 * safeSr) / safeSr;
    const double A = std::pow(10.0, gainDb / 40.0);
    const double alpha = std::sin(w0) / (2.0 * std::max(q, 0.1));
    const double cosW0 = std::cos(w0);
    const double b0 = 1.0 + alpha * A;
    const double b1 = -2.0 * cosW0;
    const double b2 = 1.0 - alpha * A;
    const double a0 = 1.0 + alpha / A;
    const double a1 = -2.0 * cosW0;
    const double a2 = 1.0 - alpha / A;

    const double w = kTwoPi * std::clamp(hz, 1.0, 0.49999 * safeSr) / safeSr;
    const std::complex<double> z1 = std::polar(1.0, -w);
    const std::complex<double> z2 = z1 * z1;
    return (b0 + b1 * z1 + b2 * z2) / (a0 + a1 * z1 + a2 * z2);
}

inline constexpr double kZPlaneOutputTrim = 0.78;

inline double zPlaneMagDb(double hz, double morph01, double shift01, double res01, double sampleRate) noexcept {
    const auto stages = zPlaneMorph(morph01, shift01, res01, sampleRate);
    std::complex<double> h(1.0, 0.0);
    for (const auto& s : stages)
        h *= peakingResponse(hz, s.hz, s.q, s.gainDb, sampleRate);
    return 20.0 * std::log10(std::max(std::abs(h) * kZPlaneOutputTrim, 1.0e-6));
}

// Analytical small-signal magnitude response of Post-P1 Ladder + 5-Band Parallel Talking Bandpass (at osRate).
inline double postP1MagDb(double hz, double amt01, double tone01, double char01, double sampleRate) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double amt = std::clamp(amt01, 0.0, 1.0);
    const double cutoff = std::clamp(55.0 * std::exp2(std::clamp(tone01, 0.0, 1.0) * 8.1), 45.0, 0.42 * sr);
    const double res = std::clamp(0.12 + 0.76 * amt, 0.0, 0.88);
    const double k = 4.0 * res; // 4-pole ladder feedback gain (small-signal)
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> p = 1.0 / std::complex<double>(1.0, r);
    const std::complex<double> p4 = p * p * p * p;
    const double comp = 1.0 / (1.0 + 0.40 * amt);
    // Small-signal Post-Pole-1 ladder with passband compensation (1 + 0.5*k) * drive
    const double drive = 1.0 + 2.8 * amt;
    const std::complex<double> hLad = ((1.0 + 0.5 * k) * drive * p4) / (1.0 + k * p4) * comp;

    const double morphBp = std::clamp((char01 - 0.35) / 0.35, 0.0, 1.0);
    if (morphBp <= 1.0e-5)
        return 20.0 * std::log10(std::max(std::abs(hLad), 1.0e-6));

    constexpr std::array<double, 5> kSpread{0.58, 0.80, 1.0, 1.32, 1.72};
    constexpr std::array<double, 5> kWeight{0.42, 0.36, 0.44, 0.32, 0.26};
    const double q = 1.6 + 4.8 * amt;
    const double inGain = 0.95 + 1.35 * amt;
    std::complex<double> hBp(0.0, 0.0);
    for (std::size_t i = 0; i < 5; ++i) {
        const double f = std::clamp(cutoff * kSpread[i], 45.0, 0.42 * sr);
        hBp += kWeight[i] * svfBp(hz, f, q, sr);
    }
    const std::complex<double> hTalk = hBp * (inGain * 1.15);
    const std::complex<double> hMix = hLad * (1.0 - morphBp) + hTalk * morphBp;
    return 20.0 * std::log10(std::max(std::abs(hMix), 1.0e-6));
}

// Analytical small-signal magnitude response of 12-Pole Allpass Phaser (left channel, at osRate).
inline double phaser12MagDb(double hz, double depth01, double tone01, double char01, double sampleRate) noexcept {
    const double depth = std::clamp(depth01, 0.0, 1.0);
    if (depth <= 1.0e-5)
        return 0.0;
    const double sr = std::max(sampleRate, 8000.0);
    const double centerHz = std::clamp(120.0 * std::exp2(std::clamp(tone01, 0.0, 1.0) * 5.8), 40.0, 0.42 * sr);
    const double fb = (std::clamp(char01, 0.0, 1.0) - 0.5) * 1.56;
    const double t = std::tan(kPi * centerHz / sr);
    const double c = std::clamp((1.0 - t) / (1.0 + t), -0.985, 0.995);
    const double w = kTwoPi * std::clamp(hz, 1.0, 0.49999 * sr) / sr;
    const std::complex<double> z1 = std::polar(1.0, -w);
    const std::complex<double> ap1 = (-c + z1) / (1.0 - c * z1);
    std::complex<double> ap12(1.0, 0.0);
    for (int i = 0; i < 12; ++i)
        ap12 *= ap1;
    // Closed-loop allpass with 1-sample feedback z^-1: H_ap = ap12 / (1 - fb * z^-1 * ap12)
    const std::complex<double> hAp = ap12 / (1.0 - fb * z1 * ap12);
    const std::complex<double> hWet = 0.5 * (1.0 + hAp);
    const std::complex<double> hOut = (1.0 - depth) + depth * hWet;
    return 20.0 * std::log10(std::max(std::abs(hOut), 1.0e-6));
}

// Shared LUT-ADAA2 effective drive & static transfer curve law (shared by Engine LUT module and UI Graph).
inline double lutDriveGain(double amt01, double curveDrive01) noexcept HBA_NONBLOCKING {
    const double a = std::clamp(amt01, 0.0, 1.0);
    const double d = std::clamp(curveDrive01, 0.0, 1.0);
    return 0.65 + 3.8 * (a * (0.45 + 0.85 * d));
}

inline double lutBiasOffset(double tone01) noexcept HBA_NONBLOCKING {
    return (std::clamp(tone01, 0.0, 1.0) - 0.5) * 0.70;
}

inline double lutStaticTransfer(const LutAdaa2Table& table, double x, double amt01, double tone01, double char01,
                                double curveDrive01) noexcept HBA_NONBLOCKING {
    const double drive = lutDriveGain(amt01, curveDrive01);
    const double bias = lutBiasOffset(tone01);
    const double mix = std::clamp(char01, 0.0, 1.0);
    const double dcOffset = table.eval(bias);
    const double shaped = table.eval(x * drive + bias) - dcOffset;
    const double makeup = 1.0 / (1.0 + 0.25 * std::max(0.0, drive - 1.0));
    return x + mix * (shaped * makeup - x);
}

// Exact 3-way STN fuzzy raised-cosine soft masks (JAES 2023):
// Given horizontal median M_H (sines) and vertical median M_V (transients), computes
// mS + mT + mN == 1.000000 identically on every frequency bin!
inline std::array<float, 3> stnFuzzyMasks(float mH, float mV, float focus01) noexcept HBA_NONBLOCKING {
    const float eps = 1.0e-12f;
    const float denom = mH + mV + eps;
    const float rS = mH / denom;
    const float rT = mV / denom;

    // Focus narrows/sharpens the raised-cosine transition bands while preserving exact partition of unity.
    const float f = std::clamp(focus01, 0.0f, 1.0f);
    const float beta1 = 0.62f + 0.14f * f; // lower threshold (above which tonal/transient starts)
    const float beta2 = 0.84f + 0.08f * f; // upper threshold (full tonal/transient lock)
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

} // namespace bn::law
