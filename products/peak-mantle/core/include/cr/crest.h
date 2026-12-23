// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Single source of truth for Peak Mantle's analytical DSP laws, shared identically by the Engine and UI:
//   - Stage 1: Ultra-Short Dispersive Allpass Chirp section placement, complex frequency response,
//              and exact closed-form bilinear group delay (ms).
//   - Stage 2: Phase-coherent 3-band crossover magnitude (Dynamic LR4 and Precision's linear-phase splits),
//              Precision's latency, and soft-knee upward-downward OTT transfer curve with noise-floor gating.
//   - Stage 3: Static clipper transfer curves (Perceptual, Hard, Soft, Warm) and Bark tilt law.
//   - Stage 4: Safety peak limiter static transfer curve.
#pragma once

#include "cr/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/bark_masking.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/tilt.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>

namespace cr::law {

inline constexpr int kMaxChirpSections = 16;
inline constexpr int kBarkLookaheadSamples = 27;    // 26 samples delay
inline constexpr int kLimiterLookaheadSamples = 37; // 36 + 28 (TruePeakDetector::kDelay) = 64 samples

constexpr int chirpOrderCount(int orderChoice) noexcept HBA_NONBLOCKING {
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
                               int orderChoice, int polarityChoice, double sampleRate) noexcept HBA_NONBLOCKING {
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
inline double svfAllpassGroupDelayMs(double hz, double cutoffHz, double q, double sampleRate) noexcept HBA_NONBLOCKING {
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

inline double chirpGroupDelayMs(double hz, const ChirpPlan& plan, double sampleRate) noexcept HBA_NONBLOCKING {
    double totalMs = 0.0;
    for (int i = 0; i < plan.count; ++i) {
        const auto& sec = plan.sections[static_cast<std::size_t>(i)];
        if (sec.active)
            totalMs += svfAllpassGroupDelayMs(hz, sec.freqHz, sec.q, sampleRate);
    }
    return totalMs;
}

// Precision's splits are symmetric lowpasses: every band leaves at one delay and the bands sum to the input. A lowpass
// with too few taps plays a higher corner than the one asked for, so each has the length its lowest corner needs at the
// sample rate, and the lowest of them all sets the latency. A rate above 192 kHz gets 192 kHz's lengths, and the lowest
// corners land high there.
inline constexpr double kMaxSplitRate = 192000.0;

// One side of a symmetric kernel, the centre tap first.
template <int MaxHalf> struct SplitTaps {
    int half = 0;
    std::array<double, MaxHalf + 1> tap{};
};

constexpr int ceilToInt(double x) noexcept HBA_NONBLOCKING {
    const int whole = static_cast<int>(x);
    return static_cast<double>(whole) < x ? whole + 1 : whole;
}

// How many taps each side of its centre a Blackman-Harris windowed sinc needs for a -6 dB point within 1 % of `hz`:
// the window's main lobe has to fit below it.
constexpr int sincSplitHalf(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    return ceilToInt(1.33 * std::min(sampleRate, kMaxSplitRate) / hz);
}

// A 4-term Blackman-Harris window (-92 dB sidelobes).
template <int MaxHalf> inline void designSplitWindow(SplitTaps<MaxHalf>& out, int half) noexcept HBA_NONBLOCKING {
    out.half = std::min(half, MaxHalf);
    for (int m = 0; m <= out.half; ++m) {
        const double phi = hba::dsp::kPi * static_cast<double>(m) / static_cast<double>(out.half);
        out.tap[static_cast<std::size_t>(m)] =
            0.35875 + 0.48829 * std::cos(phi) + 0.14128 * std::cos(2.0 * phi) + 0.01168 * std::cos(3.0 * phi);
    }
}

// The sinc under `window`, scaled to unity at 0 Hz.
template <int MaxHalf>
inline void designSincSplit(SplitTaps<MaxHalf>& out, const SplitTaps<MaxHalf>& window, double hz,
                            double sampleRate) noexcept HBA_NONBLOCKING {
    const double w = hba::dsp::kTwoPi * std::clamp(hz / std::max(sampleRate, 8000.0), 0.0, 0.46);
    out.half = window.half;
    out.tap[0] = window.tap[0] * w / hba::dsp::kPi;
    double sum = out.tap[0];
    // sin(m w), each from the two before it.
    const double turn = 2.0 * std::cos(w);
    double sine = std::sin(w);
    double before = 0.0;
    for (int m = 1; m <= out.half; ++m) {
        const auto um = static_cast<std::size_t>(m);
        out.tap[um] = window.tap[um] * sine / (hba::dsp::kPi * static_cast<double>(m));
        sum += 2.0 * out.tap[um];
        before = std::exchange(sine, turn * sine - before);
    }
    for (int m = 0; m <= out.half; ++m)
        out.tap[static_cast<std::size_t>(m)] /= sum;
}

// The low splits need tens of milliseconds, too many taps to play one by one at a high rate. Theirs stand this many
// samples apart, near 8 kHz, and four moving averages as long fill in between them (LowSplitLine).
constexpr int lowSplitStep(double sampleRate) noexcept HBA_NONBLOCKING {
    return std::clamp(static_cast<int>(sampleRate / 8000.0 + 0.5), 1, static_cast<int>(kMaxSplitRate / 8000.0));
}

// A low split is a 3-term Blackman-Harris window played as the lowpass itself, as long as its corner is low: it never
// rings, and at every corner it falls by 22 dB in the octave above, close to Direct's LR4. This many periods of its
// corner, end to end, put the -6 dB point on it.
inline constexpr double kLowSplitPeriods = 1.136976;

constexpr int lowSplitHalf(double lowestHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return ceilToInt(0.5 * kLowSplitPeriods / lowestHz * std::min(sampleRate, kMaxSplitRate) /
                     lowSplitStep(sampleRate));
}
// The rate whose taps stand closest, and so needs the most of them.
inline constexpr double kClosestLowSplitRate = 11999.0;

constexpr int lowSplitDelay(double lowestHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const int step = lowSplitStep(sampleRate);
    return lowSplitHalf(lowestHz, sampleRate) * step + 2 * (step - 1);
}

// `lowestHz` is the lowest corner the split is ever given, which the taps it may use are counted for.
template <int MaxHalf>
inline void designLowSplit(SplitTaps<MaxHalf>& out, double hz, double lowestHz,
                           double sampleRate) noexcept HBA_NONBLOCKING {
    // The averages droop by a little at the corner, so the window is that much shorter.
    const double corner = hz * lowSplitStep(sampleRate) / sampleRate;
    const double half = std::min(0.5 * (kLowSplitPeriods - 5.186 * corner * corner) / corner,
                                 static_cast<double>(lowSplitHalf(lowestHz, sampleRate)));
    out.half = std::min(static_cast<int>(half), MaxHalf);
    double sum = 0.0;
    // cos(m pi / half), each from the two before it.
    const double turn = std::cos(hba::dsp::kPi / half);
    double cosine = 1.0;
    double before = turn;
    for (int m = 0; m <= out.half; ++m) {
        const double tap = 0.42323 + 0.49755 * cosine + 0.07922 * (2.0 * cosine * cosine - 1.0);
        out.tap[static_cast<std::size_t>(m)] = tap;
        sum += m == 0 ? tap : 2.0 * tap;
        before = std::exchange(cosine, 2.0 * turn * cosine - before);
    }
    for (int m = 0; m <= out.half; ++m)
        out.tap[static_cast<std::size_t>(m)] /= sum;
}

// The zero-phase response at `hz` of symmetric taps `step` samples apart.
template <int MaxHalf>
inline double splitResponse(const SplitTaps<MaxHalf>& taps, double hz, double sampleRate,
                            int step = 1) noexcept HBA_NONBLOCKING {
    const double w = hba::dsp::kTwoPi * std::clamp(hz, 0.0, 0.5 * sampleRate) * static_cast<double>(step) / sampleRate;
    double acc = taps.tap[0];
    for (int m = 1; m <= taps.half; ++m)
        acc += 2.0 * taps.tap[static_cast<std::size_t>(m)] * std::cos(w * static_cast<double>(m));
    return acc;
}

// A low split as it plays, its four moving averages included.
template <int MaxHalf>
inline double lowSplitResponse(const SplitTaps<MaxHalf>& taps, double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    const int step = lowSplitStep(sampleRate);
    const double w = hba::dsp::kPi * std::clamp(hz, 0.0, 0.5 * sampleRate) / sampleRate;
    const double average = w > 1.0e-9 ? std::sin(w * step) / (step * std::sin(w)) : 1.0;
    return splitResponse(taps, hz, sampleRate, step) * average * average * average * average;
}

// Stage 2's splits, at Low Xover's lowest and High Xover's lowest.
inline constexpr double kLowXoverMinHz = 60.0;
inline constexpr double kHighXoverMinHz = 1000.0;
inline constexpr int kOttLowMaxHalf = lowSplitHalf(kLowXoverMinHz, kClosestLowSplitRate);
inline constexpr int kOttHighMaxHalf = sincSplitHalf(kHighXoverMinHz, kMaxSplitRate);
using OttLowTaps = SplitTaps<kOttLowMaxHalf>;
using OttHighTaps = SplitTaps<kOttHighMaxHalf>;

constexpr int ottSplitDelay(double sampleRate) noexcept HBA_NONBLOCKING {
    return lowSplitDelay(kLowXoverMinHz, sampleRate);
}
constexpr int ottHighHalf(double sampleRate) noexcept HBA_NONBLOCKING {
    return std::min(std::max(128, sincSplitHalf(kHighXoverMinHz, sampleRate)), ottSplitDelay(sampleRate));
}

// Stage 3's: 220 Hz a low split, 1.2 and 4.5 kHz windowed sincs.
inline constexpr std::array<double, 3> kBarkClipSplitsHz{220.0, 1200.0, 4500.0};
inline constexpr int kClipLowMaxHalf = lowSplitHalf(kBarkClipSplitsHz[0], kClosestLowSplitRate);
inline constexpr int kClipSincMaxHalf = sincSplitHalf(kBarkClipSplitsHz[1], kMaxSplitRate);
using ClipLowTaps = SplitTaps<kClipLowMaxHalf>;
using ClipSincTaps = SplitTaps<kClipSincMaxHalf>;

constexpr int clipSplitDelay(double sampleRate) noexcept HBA_NONBLOCKING {
    return lowSplitDelay(kBarkClipSplitsHz[0], sampleRate);
}
constexpr int clipSincHalf(int split, double sampleRate) noexcept HBA_NONBLOCKING {
    const double hz = kBarkClipSplitsHz[static_cast<std::size_t>(split)];
    return std::min(std::max(32, sincSplitHalf(hz, sampleRate)), clipSplitDelay(sampleRate));
}

// Precision's latency: Stage 2's splits, Stage 3's with its lookahead (26) and oversampling (6), Stage 4's lookahead.
inline constexpr int kClipLookaheadDelay = kBarkLookaheadSamples - 1 + 6;
inline constexpr int kLimiterDelay = 64;
constexpr int precisionLatencySamples(double sampleRate) noexcept HBA_NONBLOCKING {
    return ottSplitDelay(sampleRate) + clipSplitDelay(sampleRate) + kClipLookaheadDelay + kLimiterDelay;
}
// The most any rate reports.
inline constexpr int kMaxPrecisionLatency = precisionLatencySamples(kMaxSplitRate);

inline std::pair<double, double> clampCrossovers(double lowHz, double highHz,
                                                 double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double lo = std::clamp(std::isfinite(lowHz) ? lowHz : 160.0, kLowXoverMinHz, std::min(500.0, 0.20 * sr));
    const double hi = std::clamp(std::isfinite(highHz) ? highHz : 2600.0, std::max(kHighXoverMinHz, lo * 2.0),
                                 std::min(10000.0, 0.42 * sr));
    return {lo, hi};
}

// Soft-knee exceedance: C^1 quadratic knee of width `kneeDb`, 0 below -knee/2, linear above +knee/2.
inline double softExceedDb(double x, double kneeDb = 4.0) noexcept HBA_NONBLOCKING {
    const double half = 0.5 * kneeDb;
    if (x <= -half)
        return 0.0;
    if (x >= half)
        return x;
    const double u = x + half;
    return (u * u) / (2.0 * kneeDb);
}

// Smooth upward noise-floor fade so silence (< -78 dBFS) is never boosted into hiss.
inline double upwardNoiseFloorFade(double levelDb) noexcept HBA_NONBLOCKING {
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
                            double depth01, double bandGainDb, double tiltDb, int bandIndex) noexcept HBA_NONBLOCKING {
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
inline double lr4ThreeBandMag(double hz, double lowXover, double highXover, int bandIndex, double sampleRate) noexcept {
    const auto [lo, hi] = clampCrossovers(lowXover, highXover, sampleRate);
    const auto svfLp = [&](double fc) {
        const double g = hba::dsp::SvfCoefs::prewarp(fc, sampleRate);
        const double r =
            std::tan(hba::dsp::kPi * std::clamp(hz, 0.0, 0.4999 * sampleRate) / sampleRate) / std::max(g, 1.0e-12);
        const std::complex<double> s(0.0, r);
        return 1.0 / (s * s + kButterworthDamping * s + 1.0);
    };
    const auto svfHp = [&](double fc) {
        const double g = hba::dsp::SvfCoefs::prewarp(fc, sampleRate);
        const double r =
            std::tan(hba::dsp::kPi * std::clamp(hz, 0.0, 0.4999 * sampleRate) / sampleRate) / std::max(g, 1.0e-12);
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

// Exact static clipper transfer curve using precomputed linear drive/threshold (zero per-sample pow).
inline double evalClipTransferLinear(double x, ClipMode mode, double driveLin, double threshLin, double invThresh,
                                     double knee01) noexcept HBA_NONBLOCKING {
    const double knee = std::clamp(std::isfinite(knee01) ? knee01 : 0.35, 0.0, 1.0);
    const double u = (x * driveLin) * invThresh;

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
        // Unity-slope asymmetric even-harmonic shaper strictly bounded in (-1, +1), identical to Stage 3 ADAA2.
        const double kPos = 0.72 - 0.32 * knee;
        const double w = 0.35 + 0.55 * knee;
        const double soft = hba::dsp::softClip(u, kPos, 1.0);
        const double asym = hba::dsp::AsymLightShaper::eval(u);
        yNorm = (1.0 - w) * soft + w * asym;
        break;
    }
    case ClipMode::perceptual: {
        // Static envelope of the Bark Perceptual Clipper: linear below knee, smooth C^2 ceiling above.
        const double kPos = 0.96 - 0.30 * knee;
        yNorm = hba::dsp::softClip(u, kPos, 1.0);
        break;
    }
    }
    return yNorm * threshLin;
}

// Exact static clipper transfer curve shared between Stage 3 and the Clip Transfer Graph.
// `x` is linear input amplitude; returns clipped linear amplitude.
inline double evalClipTransfer(double x, ClipMode mode, double driveDb, double threshDb,
                               double knee01) noexcept HBA_NONBLOCKING {
    const double drive = hba::dsp::dbToGain(std::clamp(std::isfinite(driveDb) ? driveDb : 0.0, 0.0, 24.0));
    const double thresh =
        std::max(hba::dsp::dbToGain(std::clamp(std::isfinite(threshDb) ? threshDb : -1.0, -18.0, 0.0)), 0.05);
    return evalClipTransferLinear(x, mode, drive, thresh, 1.0 / thresh, knee01);
}

// Exact static limiter transfer curve (output dBFS for steady-state input `inDb`).
inline double limiterTransferDb(double inDb, double ceilingDb) noexcept HBA_NONBLOCKING {
    const double ceil = std::clamp(std::isfinite(ceilingDb) ? ceilingDb : -0.3, -12.0, 0.0);
    return std::min(inDb, ceil);
}

using hba::dsp::TiltCoefs;
using hba::dsp::TiltState;

} // namespace cr::law
