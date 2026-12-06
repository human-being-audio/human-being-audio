// SPDX-License-Identifier: AGPL-3.0-or-later
// Single source of truth for Crestline's analytical DSP laws, shared identically by the Engine and UI:
//   - Stage 1: Ultra-Short Dispersive Allpass Chirp section placement, complex frequency response,
//              and exact closed-form bilinear group delay (ms).
//   - Stage 2: Phase-coherent 3-band crossover magnitude (Dynamic LR4 and 257-tap Blackman-Harris FIR)
//              and soft-knee upward-downward OTT transfer curve with noise-floor gating.
//   - Stage 3: Static clipper transfer curves (Perceptual, Hard, Soft, Warm) and Bark tilt law.
//   - Stage 4: Safety peak limiter static transfer curve.
#pragma once

#include "cr/nonblocking.h"
#include "cr/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/bark_masking.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace cr::law {

inline constexpr int kMaxChirpSections = 16;
inline constexpr int kPrecisionLatencySamples = 256;
inline constexpr int kFirOttHalf = 128;
inline constexpr int kFirOttTaps = 2 * kFirOttHalf + 1; // 257 taps -> 128 samples exact delay
inline constexpr int kBarkFirHalf = 32;
inline constexpr int kBarkFirTaps = 2 * kBarkFirHalf + 1; // 65 taps -> 32 samples exact delay
inline constexpr int kBarkLookaheadSamples = 27;          // 26 samples delay (+ 32 FIR + 6 OS = 64 samples)
inline constexpr int kLimiterLookaheadSamples = 37;       // 36 + 28 (TruePeakDetector::kDelay) = 64 samples

inline constexpr std::array<double, 3> kBarkClipSplitsHz{220.0, 1200.0, 4500.0};

constexpr int chirpOrderCount(int orderChoice) noexcept CR_NONBLOCKING {
    switch (std::clamp(orderChoice, 0, 3)) {
    case 0:
        return 4;
    case 1:
        return 8;
    case 2:
        return 12;
    default:
        return 16;
    }
}

struct ChirpSection {
    double freqHz = 20000.0;
    double q = 0.7071067811865475;
    bool active = false;
};

struct ChirpPlan {
    int count = 0;
    std::array<ChirpSection, kMaxChirpSections> sections{};
};

// Golden-strided Nyquist-entry 2nd-order TPT bilinear allpass placement:
//   - Dispersion = 0% -> exact identity (0 active sections, 0 ms delay, 0.000 dB error).
//   - Dispersion > 0% -> sections smoothly enter from Nyquist (where H(z) -> +1) down to their
//     log-spaced target frequencies above `subAnchorHz`, maintaining exact |H(e^jw)| == 1.000000.
inline ChirpPlan makeChirpPlan(bool enabled, double dispersion01, double focusHz, double spread01, double subAnchorHz,
                               int orderChoice, int polarityChoice, double sampleRate) noexcept CR_NONBLOCKING {
    ChirpPlan plan{};
    const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
    const double disp = (enabled && std::isfinite(dispersion01)) ? std::clamp(dispersion01, 0.0, 1.0) : 0.0;
    const int order = chirpOrderCount(orderChoice);
    plan.count = order;

    const double fNyq = 0.495 * sr;
    for (int i = 0; i < kMaxChirpSections; ++i)
        plan.sections[static_cast<std::size_t>(i)] = {fNyq, hba::dsp::kButterworthQ, false};

    if (disp <= 1.0e-5)
        return plan;

    const double focus = std::clamp(std::isfinite(focusHz) ? focusHz : 650.0, 80.0, std::min(6000.0, 0.38 * sr));
    const double spread = std::clamp(std::isfinite(spread01) ? spread01 : 0.72, 0.0, 1.0);
    const double subHz = std::clamp(std::isfinite(subAnchorHz) ? subAnchorHz : 90.0, 20.0, 250.0);
    const double octSpan = 0.35 + 2.25 * spread;

    // Sub Anchor keeps every allpass pole strictly above the protected sub band (exact unity magnitude, zero notch).
    const double subFloor = subHz > 22.0 ? subHz * 1.45 : 75.0;
    const double fLo = std::clamp(std::max(subFloor, focus * std::pow(2.0, -octSpan)), 75.0, 0.34 * sr);
    const double fHi = std::clamp(std::max(fLo * 1.45, focus * std::pow(2.0, octSpan)), fLo * 1.25, 0.42 * sr);
    const bool split = polarityChoice == static_cast<int>(ChirpPolarity::split);

    // Coprime stride guarantees smooth spectral coverage even at low dispersion settings.
    const int stride = (order == 4) ? 3 : (order == 8) ? 5 : (order == 12) ? 5 : 7;
    constexpr double kWindow = 0.35;

    for (int i = 0; i < order; ++i) {
        const double u = order > 1 ? static_cast<double>(i) / static_cast<double>(order - 1) : 0.5;
        const double targetF = fLo * std::pow(fHi / fLo, u);
        const double rank = static_cast<double>((i * stride) % order) / static_cast<double>(order);
        const double local = std::clamp((disp * (1.0 + kWindow) - rank) / kWindow, 0.0, 1.0);
        if (local <= 1.0e-5)
            continue;
        const double w = local * local * (3.0 - 2.0 * local);
        const double fEff = fNyq * std::pow(targetF / fNyq, w);
        double qEff = hba::dsp::kButterworthQ + 0.78 * w;
        if (split)
            qEff *= ((i & 1) == 0 ? 1.22 : 0.78);
        plan.sections[static_cast<std::size_t>(i)] = {std::clamp(fEff, 40.0, fNyq), std::clamp(qEff, 0.55, 2.4), true};
    }
    return plan;
}

// Exact complex response of a single 2nd-order TPT bilinear SVF allpass section.
inline std::complex<double> svfAllpassResponse(double hz, double cutoffHz, double q, double sampleRate) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double f = std::clamp(hz, 0.0, 0.49999 * sr);
    const double g = hba::dsp::SvfCoefs::prewarp(cutoffHz, sr);
    const double r = std::tan(hba::dsp::kPi * f / sr) / std::max(g, 1.0e-12);
    const double k = 1.0 / std::max(q, 0.1);
    const std::complex<double> s(0.0, r);
    return (s * s - k * s + 1.0) / (s * s + k * s + 1.0);
}

// Exact closed-form group delay (ms) of a single 2nd-order TPT bilinear SVF allpass section.
inline double svfAllpassGroupDelayMs(double hz, double cutoffHz, double q, double sampleRate) noexcept CR_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double f = std::clamp(hz, 0.0, 0.4999 * sr);
    const double g = hba::dsp::SvfCoefs::prewarp(cutoffHz, sr);
    const double r = std::tan(hba::dsp::kPi * f / sr) / std::max(g, 1.0e-12);
    const double r2 = r * r;
    const double k = 1.0 / std::max(q, 0.1);
    const double oneMinusR2 = 1.0 - r2;
    const double den = oneMinusR2 * oneMinusR2 + k * k * r2;
    const double tauSamples = (k * (1.0 + r2) * (1.0 + g * g * r2)) / std::max(g * den, 1.0e-18);
    return tauSamples * (1000.0 / sr);
}

inline std::complex<double> chirpResponse(double hz, const ChirpPlan& plan, double sampleRate) noexcept {
    std::complex<double> h(1.0, 0.0);
    for (int i = 0; i < plan.count; ++i) {
        const auto& sec = plan.sections[static_cast<std::size_t>(i)];
        if (sec.active)
            h *= svfAllpassResponse(hz, sec.freqHz, sec.q, sampleRate);
    }
    return h;
}

inline double chirpGroupDelayMs(double hz, const ChirpPlan& plan, double sampleRate) noexcept CR_NONBLOCKING {
    double totalMs = 0.0;
    for (int i = 0; i < plan.count; ++i) {
        const auto& sec = plan.sections[static_cast<std::size_t>(i)];
        if (sec.active)
            totalMs += svfAllpassGroupDelayMs(hz, sec.freqHz, sec.q, sampleRate);
    }
    return totalMs;
}

// Exact Blackman-Harris windowed-sinc linear-phase FIR lowpass kernel (length 2*Half + 1).
template <int Half>
inline void designBlackmanHarrisLowpass(std::array<double, 2 * Half + 1>& out, double cutoffHz,
                                        double sampleRate) noexcept CR_NONBLOCKING {
    constexpr int kTaps = 2 * Half + 1;
    const double sr = std::max(sampleRate, 8000.0);
    const double fc = std::clamp(cutoffHz, 20.0, 0.46 * sr);
    const double normFc = fc / sr;
    const double invNm1 = 1.0 / static_cast<double>(kTaps - 1);
    double sum = 0.0;
    for (int n = 0; n < kTaps; ++n) {
        const int m = n - Half;
        const double phi = hba::dsp::kTwoPi * static_cast<double>(n) * invNm1;
        // 4-term Blackman-Harris window (-92 dB sidelobes, clean transition).
        const double w = 0.35875 - 0.48829 * std::cos(phi) + 0.14128 * std::cos(2.0 * phi) - 0.01168 * std::cos(3.0 * phi);
        const double sinc = (m == 0) ? (2.0 * normFc) : (std::sin(hba::dsp::kTwoPi * normFc * m) / (hba::dsp::kPi * m));
        const double v = sinc * w;
        out[static_cast<std::size_t>(n)] = v;
        sum += v;
    }
    const double invSum = std::abs(sum) > 1.0e-12 ? 1.0 / sum : 1.0;
    for (double& v : out)
        v *= invSum;
}

// Evaluates the exact zero-phase real frequency response of a symmetric odd-length FIR lowpass at `hz`.
template <int Half>
inline double firLowpassMagnitude(const std::array<double, 2 * Half + 1>& h, double hz,
                                  double sampleRate) noexcept CR_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double w = hba::dsp::kTwoPi * std::clamp(hz, 0.0, 0.5 * sr) / sr;
    double acc = h[static_cast<std::size_t>(Half)];
    for (int m = 1; m <= Half; ++m)
        acc += 2.0 * h[static_cast<std::size_t>(Half + m)] * std::cos(w * static_cast<double>(m));
    return acc;
}

inline std::pair<double, double> clampCrossovers(double lowHz, double highHz, double sampleRate) noexcept CR_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double lo = std::clamp(std::isfinite(lowHz) ? lowHz : 160.0, 60.0, std::min(500.0, 0.20 * sr));
    const double hi = std::clamp(std::isfinite(highHz) ? highHz : 2600.0, std::max(1000.0, lo * 2.0),
                                 std::min(10000.0, 0.42 * sr));
    return {lo, hi};
}

// Soft-knee exceedance: C^1 quadratic knee of width `kneeDb`, 0 below -knee/2, linear above +knee/2.
inline double softExceedDb(double x, double kneeDb = 4.0) noexcept CR_NONBLOCKING {
    const double half = 0.5 * kneeDb;
    if (x <= -half)
        return 0.0;
    if (x >= half)
        return x;
    const double u = x + half;
    return (u * u) / (2.0 * kneeDb);
}

// Smooth upward noise-floor fade so silence (< -78 dBFS) is never boosted into hiss.
inline double upwardNoiseFloorFade(double levelDb) noexcept CR_NONBLOCKING {
    constexpr double kSilenceDb = -78.0;
    constexpr double kFullDb = -64.0;
    if (levelDb <= kSilenceDb)
        return 0.0;
    if (levelDb >= kFullDb)
        return 1.0;
    const double u = (levelDb - kSilenceDb) / (kFullDb - kSilenceDb);
    return u * u * (3.0 - 2.0 * u);
}

// Shared OTT upward-downward gain change (dB) for one band at detector level `levelDb`.
// Used identically by Stage 2 in the Engine and by the Multiband Transfer Graph in the UI.
inline double ottBandGainDb(double levelDb, double downThreshDb, double downRatio, double upThreshDb, double upRatio,
                            double depth01, double bandGainDb, double tiltDb, int bandIndex) noexcept CR_NONBLOCKING {
    const double d = std::clamp(std::isfinite(depth01) ? depth01 : 0.0, 0.0, 1.0);
    const double rDown = std::clamp(std::isfinite(downRatio) ? downRatio : 4.0, 1.0, 20.0);
    const double rUp = std::clamp(std::isfinite(upRatio) ? upRatio : 3.0, 1.0, 8.0);
    const double tDown = std::clamp(std::isfinite(downThreshDb) ? downThreshDb : -18.0, -48.0, 0.0);
    const double tUp = std::min(std::clamp(std::isfinite(upThreshDb) ? upThreshDb : -38.0, -64.0, -8.0), tDown - 2.0);

    // Downward compression above tDown.
    const double downExcess = softExceedDb(levelDb - tDown, 4.0);
    const double downDelta = -(1.0 - 1.0 / rDown) * downExcess;

    // Upward expansion/compression below tUp, smoothly gated above -78 dBFS floor and capped at +18 dB.
    const double upShortfall = softExceedDb(tUp - levelDb, 4.0);
    const double upRaw = std::min(18.0, (1.0 - 1.0 / rUp) * upShortfall);
    const double upDelta = upRaw * upwardNoiseFloorFade(levelDb);

    const double tilt = std::clamp(std::isfinite(tiltDb) ? tiltDb : 0.0, -6.0, 6.0);
    const double tiltBand = (bandIndex == 0) ? -0.5 * tilt : (bandIndex == 2 ? 0.5 * tilt : 0.0);
    const double staticGain = std::clamp(std::isfinite(bandGainDb) ? bandGainDb : 0.0, -12.0, 12.0) + tiltBand;

    return d * (downDelta + upDelta) + staticGain;
}

inline constexpr double kButterworthDamping = 1.0 / hba::dsp::kButterworthQ;

// Analytical LR4 crossover band magnitude (0 = Low, 1 = Mid, 2 = High) at `hz`.
inline double lr4ThreeBandMag(double hz, double lowXover, double highXover, int bandIndex,
                              double sampleRate) noexcept {
    const auto [lo, hi] = clampCrossovers(lowXover, highXover, sampleRate);
    const auto svfLp = [&](double fc) {
        const double g = hba::dsp::SvfCoefs::prewarp(fc, sampleRate);
        const double r = std::tan(hba::dsp::kPi * std::clamp(hz, 0.0, 0.4999 * sampleRate) / sampleRate) /
                         std::max(g, 1.0e-12);
        const std::complex<double> s(0.0, r);
        return 1.0 / (s * s + kButterworthDamping * s + 1.0);
    };
    const auto svfHp = [&](double fc) {
        const double g = hba::dsp::SvfCoefs::prewarp(fc, sampleRate);
        const double r = std::tan(hba::dsp::kPi * std::clamp(hz, 0.0, 0.4999 * sampleRate) / sampleRate) /
                         std::max(g, 1.0e-12);
        const std::complex<double> s(0.0, r);
        return (s * s) / (s * s + kButterworthDamping * s + 1.0);
    };
    const auto lpLo = svfLp(lo) * svfLp(lo);
    const auto hpLo = svfHp(lo) * svfHp(lo);
    const auto lpHi = svfLp(hi) * svfLp(hi);
    const auto hpHi = svfHp(hi) * svfHp(hi);
    if (bandIndex == 0)
        return std::abs(lpLo);
    if (bandIndex == 1)
        return std::abs(hpLo * lpHi);
    return std::abs(hpLo * hpHi);
}

// Exact static clipper transfer curve shared between Stage 3 and the Clip Transfer Graph.
// `x` is linear input amplitude; returns clipped linear amplitude.
inline double evalClipTransfer(double x, ClipMode mode, double driveDb, double threshDb, double knee01) noexcept
    CR_NONBLOCKING {
    const double drive = hba::dsp::dbToGain(std::clamp(std::isfinite(driveDb) ? driveDb : 0.0, 0.0, 24.0));
    const double thresh = std::max(hba::dsp::dbToGain(std::clamp(std::isfinite(threshDb) ? threshDb : -1.0, -18.0, 0.0)),
                                   0.05);
    const double knee = std::clamp(std::isfinite(knee01) ? knee01 : 0.35, 0.0, 1.0);
    const double u = (x * drive) / thresh;

    double yNorm = u;
    switch (mode) {
    case ClipMode::hard:
        yNorm = hba::dsp::HardClipShaper::eval(u);
        break;
    case ClipMode::soft: {
        // Knee 0% -> near-hard (0.95), Knee 100% -> wide C^2 tanh shoulder (0.35).
        const double kPos = 0.95 - 0.60 * knee;
        yNorm = hba::dsp::softClip(u, kPos, 1.0);
        break;
    }
    case ClipMode::warm: {
        // Smooth asymmetric even-harmonic clipper (gentler negative ceiling, firmer positive ceiling).
        const double posScale = 1.0 - 0.22 * knee;
        const double negScale = 1.0;
        const double kPos = 0.72 - 0.32 * knee;
        if (u >= 0.0)
            yNorm = posScale * hba::dsp::softClip(u / posScale, kPos, 1.0);
        else
            yNorm = negScale * hba::dsp::softClip(u / negScale, std::min(0.92, kPos + 0.14), 1.0);
        break;
    }
    case ClipMode::perceptual: {
        // Static envelope of the Bark Perceptual Clipper: linear below knee, smooth C^2 ceiling above.
        const double kPos = 0.96 - 0.30 * knee;
        yNorm = hba::dsp::softClip(u, kPos, 1.0);
        break;
    }
    }
    return yNorm * thresh;
}

// Exact static limiter transfer curve (output dBFS for steady-state input `inDb`).
inline double limiterTransferDb(double inDb, double ceilingDb) noexcept CR_NONBLOCKING {
    const double ceil = std::clamp(std::isfinite(ceilingDb) ? ceilingDb : -0.3, -12.0, 0.0);
    return std::min(inDb, ceil);
}

// Exact TPT bilinear 1st-order tilt EQ pivoted at 1 kHz (0.000 dB at 1 kHz, +/-0.5*tiltDb at extremes).
struct TiltCoefs {
    double g = 0.0;
    double lowGain = 1.0;
    double highGain = 1.0;

    static TiltCoefs make(double tiltDb, double sampleRate) noexcept CR_NONBLOCKING {
        const double sr = std::max(sampleRate, 8000.0);
        const double db = std::clamp(std::isfinite(tiltDb) ? tiltDb : 0.0, -6.0, 6.0);
        const double a = hba::dsp::dbToGain(0.5 * db);
        const double gPivot = std::tan(hba::dsp::kPi * std::min(1000.0, 0.45 * sr) / sr);
        const double gEff = gPivot * std::max(a, 1.0e-6);
        return {gEff / (1.0 + gEff), 1.0 / std::max(a, 1.0e-6), a};
    }
};

struct TiltState {
    double s = 0.0;
    void reset() noexcept CR_NONBLOCKING { s = 0.0; }
    double process(const TiltCoefs& c, double x) noexcept CR_NONBLOCKING {
        const double v = (x - s) * c.g;
        const double lp = v + s;
        s = lp + v;
        const double hp = x - lp;
        return c.lowGain * lp + c.highGain * hp;
    }
};

} // namespace cr::law
