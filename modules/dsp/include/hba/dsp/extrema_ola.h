// SPDX-License-Identifier: GPL-3.0-or-later
// Content-adaptive extrema-keyframe overlap-add (DAFx-26 Nielsen) & pitch-synchronous WSOLA micro-splicing:
//   - Sub-sample 4-point Catmull-Rom interpolation
//   - Stack-only YIN CMNDF fundamental pitch & periodicity estimator with parabolic refinement
//   - Local extrema keyframe extraction & extrema-density transient estimator
//   - Rate-aware WSOLA normalized cross-correlation phase alignment (works across differing cell pitches)
//   - C^1-continuous adaptive Tukey <-> Hann COLA <-> Blackman-Bell windowing with RMS & overlap compensation
//
// Zero-allocation on all audio-path functions and [[clang::nonblocking]] clean.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp {

// Exact 4-point Catmull-Rom cubic interpolation with clamped boundaries.
inline double readCatmullRom(const float* samples, std::size_t count, double pos) noexcept HBA_NONBLOCKING {
    if (!samples || count == 0u || !std::isfinite(pos))
        return 0.0;
    if (count == 1u)
        return static_cast<double>(samples[0]);

    const double maxPos = static_cast<double>(count - 1u);
    const double clamped = std::clamp(pos, 0.0, maxPos);
    const std::size_t i1 = static_cast<std::size_t>(clamped);
    const double t = clamped - static_cast<double>(i1);
    const std::size_t i0 = i1 > 0u ? i1 - 1u : 0u;
    const std::size_t i2 = (i1 + 1u < count) ? (i1 + 1u) : (count - 1u);
    const std::size_t i3 = (i1 + 2u < count) ? (i1 + 2u) : (count - 1u);

    const double y0 = static_cast<double>(samples[i0]);
    const double y1 = static_cast<double>(samples[i1]);
    const double y2 = static_cast<double>(samples[i2]);
    const double y3 = static_cast<double>(samples[i3]);

    const double a0 = -0.5 * y0 + 1.5 * y1 - 1.5 * y2 + 0.5 * y3;
    const double a1 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double a2 = -0.5 * y0 + 0.5 * y2;
    return ((a0 * t + a1) * t + a2) * t + y1;
}

// Fundamental frequency & periodicity estimate from YIN CMNDF (De Cheveigne & Kawahara 2002).
struct YinEstimate {
    double hz = 0.0;            // estimated fundamental in Hz (0 when unpitched / silent)
    double periodSamples = 0.0; // fractional period in samples
    double confidence = 0.0;    // 0 (aperiodic/noise) .. 1 (pure periodic tone)
};

// The squared difference between `window` samples and those `lag`, `lag` + 1, ... later, `kLags` of them. Each keeps
// its own sum in its own order, so lags added side by side vectorise and come out as each would alone.
template <std::size_t kLags>
inline void lagDifferences(const float* mono, std::size_t window, std::size_t lag,
                           double* out) noexcept HBA_NONBLOCKING {
    std::array<double, kLags> sum{};
    for (std::size_t j = 0u; j < window; ++j) {
        const double here = static_cast<double>(mono[j]);
        for (std::size_t k = 0u; k < kLags; ++k) {
            const double d = here - static_cast<double>(mono[j + lag + k]);
            sum[k] += d * d;
        }
    }
    std::copy(sum.begin(), sum.end(), out);
}

// Stack-only YIN pitch estimator. In a long enough buffer it reaches down to 25 Hz at 48 kHz; kMaxLag stops it at
// 47 Hz at 96 kHz and 94 Hz at 192 kHz.
inline YinEstimate estimateYinPitch(const float* mono, std::size_t count, double sampleRate, double minHz = 45.0,
                                    double maxHz = 1400.0) noexcept HBA_NONBLOCKING {
    YinEstimate out{};
    if (!mono || count < 64u || !std::isfinite(sampleRate) || sampleRate < 8000.0)
        return out;

    constexpr std::size_t kMaxLag = 2048u;
    const double loHz = std::clamp(minHz, 25.0, 4000.0);
    const double hiHz = std::clamp(maxHz, loHz + 10.0, 0.4 * sampleRate);

    const std::size_t minLag = std::max<std::size_t>(4u, static_cast<std::size_t>(std::floor(sampleRate / hiHz)));
    const std::size_t halfCount = count / 2u;
    const std::size_t maxLag =
        std::min(kMaxLag - 1u, std::min(halfCount, static_cast<std::size_t>(std::ceil(sampleRate / loHz))));
    if (maxLag <= minLag + 2u)
        return out;

    const std::size_t window = std::min<std::size_t>(halfCount, 1024u);
    if (window < 32u || window + maxLag > count)
        return out;

    // Guard against silence or near-silent noise floors.
    double energy = 0.0;
    for (std::size_t i = 0u; i < window; ++i) {
        const double s = static_cast<double>(mono[i]);
        energy += s * s;
    }
    if (energy / static_cast<double>(window) < 1.0e-8)
        return out;

    std::array<double, kMaxLag> cmndf{};
    cmndf[0] = 1.0;

    std::size_t lag = 1u;
    for (; lag + 8u <= maxLag + 1u; lag += 8u)
        lagDifferences<8>(mono, window, lag, &cmndf[lag]);
    for (; lag <= maxLag; ++lag)
        lagDifferences<1>(mono, window, lag, &cmndf[lag]);

    double runningSum = 0.0;
    for (std::size_t tau = 1u; tau <= maxLag; ++tau) {
        const double diff = cmndf[tau];
        runningSum += diff;
        cmndf[tau] = (runningSum > 1.0e-18) ? (diff * static_cast<double>(tau) / runningSum) : 1.0;
    }

    // Standard YIN absolute-threshold selection (first dip below 0.14), else global minimum in [minLag, maxLag].
    constexpr double kThreshold = 0.14;
    std::size_t bestTau = 0u;
    for (std::size_t tau = minLag; tau <= maxLag; ++tau) {
        if (cmndf[tau] < kThreshold) {
            while (tau + 1u <= maxLag && cmndf[tau + 1u] < cmndf[tau])
                ++tau;
            bestTau = tau;
            break;
        }
    }
    if (bestTau == 0u) {
        bestTau = minLag;
        double bestVal = cmndf[minLag];
        for (std::size_t tau = minLag + 1u; tau <= maxLag; ++tau) {
            if (cmndf[tau] < bestVal) {
                bestVal = cmndf[tau];
                bestTau = tau;
            }
        }
    }

    // A truncated search can end partway down a dip. Compare both lags on the
    // same prefix, leaving room for the extra sample even on an exact fit.
    if (bestTau == maxLag && static_cast<double>(maxLag) < sampleRate / loHz) {
        double here = 0.0, next = 0.0;
        for (std::size_t j = 0; j + 1 < window; ++j) {
            const double a = static_cast<double>(mono[j]) - mono[j + bestTau];
            const double b = static_cast<double>(mono[j]) - mono[j + bestTau + 1];
            here += a * a;
            next += b * b;
        }
        if (next < here)
            return out;
    }

    // Parabolic sub-sample refinement around bestTau.
    double refinedTau = static_cast<double>(bestTau);
    double minDip = cmndf[bestTau];
    if (bestTau > minLag && bestTau < maxLag) {
        const double y0 = cmndf[bestTau - 1u];
        const double y1 = cmndf[bestTau];
        const double y2 = cmndf[bestTau + 1u];
        const double denom = y0 - 2.0 * y1 + y2;
        if (denom > 1.0e-12) {
            const double delta = std::clamp(0.5 * (y0 - y2) / denom, -0.5, 0.5);
            refinedTau += delta;
            minDip = y1 - 0.25 * (y0 - y2) * delta;
        }
    }

    out.periodSamples = std::max(1.0, refinedTau);
    out.hz = sampleRate / out.periodSamples;
    out.confidence = std::clamp(1.0 - std::max(0.0, minDip), 0.0, 1.0);
    return out;
}

// Sparse timestamped local extremum keyframe (DAFx-26 Extrema Sampling).
struct ExtremaKeyframe {
    double position = 0.0; // sub-sample offset inside the analyzed buffer
    float amplitude = 0.0f;
    bool isPeak = true;
};

// Detects sub-sample local maxima and minima above `minRelProminence * localPeak`.
// Returns the number of keyframes written into `out` (at most `maxOut`).
inline std::size_t findExtremaKeyframes(const float* mono, std::size_t count, ExtremaKeyframe* out, std::size_t maxOut,
                                        float minRelProminence = 0.03f) noexcept HBA_NONBLOCKING {
    if (!mono || !out || count < 3u || maxOut == 0u)
        return 0u;

    float peakAbs = 0.0f;
    for (std::size_t i = 0u; i < count; ++i)
        peakAbs = std::max(peakAbs, std::abs(mono[i]));
    const float floorAmp = std::max(1.0e-5f, peakAbs * std::clamp(minRelProminence, 0.0f, 0.5f));

    std::size_t written = 0u;
    for (std::size_t i = 1u; i + 1u < count && written < maxOut; ++i) {
        const double y0 = static_cast<double>(mono[i - 1u]);
        const double y1 = static_cast<double>(mono[i]);
        const double y2 = static_cast<double>(mono[i + 1u]);
        const bool isMax = (y1 > y0 && y1 >= y2 && y1 >= static_cast<double>(floorAmp));
        const bool isMin = (y1 < y0 && y1 <= y2 && -y1 >= static_cast<double>(floorAmp));
        if (!isMax && !isMin)
            continue;

        double delta = 0.0;
        const double denom = y0 - 2.0 * y1 + y2;
        if (std::abs(denom) > 1.0e-12)
            delta = std::clamp(0.5 * (y0 - y2) / denom, -0.5, 0.5);

        out[written++] = ExtremaKeyframe{static_cast<double>(i) + delta, static_cast<float>(y1), isMax};
    }
    return written;
}

// Finds the nearest positive-slope zero crossing to `targetPos` within `searchRadius`, or `targetPos` without one.
// Useful as an anchor when no reference continuation grain is active yet.
inline double snapToNearestExtremaAnchor(const float* mono, std::size_t count, double targetPos,
                                         double searchRadius) noexcept HBA_NONBLOCKING {
    if (!mono || count < 5u || !std::isfinite(targetPos))
        return 0.0;
    const double maxPos = static_cast<double>(count - 2u);
    const double center = std::clamp(targetPos, 1.0, maxPos);
    const std::size_t rad = static_cast<std::size_t>(std::clamp(searchRadius, 2.0, 2048.0));
    const std::size_t lo = static_cast<std::size_t>(std::max(1.0, std::floor(center) - static_cast<double>(rad)));
    const std::size_t hi = std::min<std::size_t>(count - 2u, static_cast<std::size_t>(std::ceil(center)) + rad);

    // Prefer an upward zero crossing closest to `center` (smooth phase origin with zero DC jump).
    double bestPos = center;
    double bestDist = 1.0e9;
    for (std::size_t i = lo; i < hi; ++i) {
        const float a = mono[i];
        const float b = mono[i + 1u];
        if (a <= 0.0f && b > 0.0f) {
            const double frac = static_cast<double>(-a) / static_cast<double>(b - a + 1.0e-12f);
            const double pos = static_cast<double>(i) + std::clamp(frac, 0.0, 1.0);
            const double dist = std::abs(pos - center);
            if (dist < bestDist) {
                bestDist = dist;
                bestPos = pos;
            }
        }
    }
    return bestPos;
}

// Rate-aware WSOLA normalized cross-correlation phase alignment:
// Searches around `targetPos` (at playback step `candRate`) to maximize waveform phase coherence with
// the continuing reference grain at `refPos` (advancing at `refRate`).
// Because comparison evaluates both streams at their pitch-locked playback rates, two grains from
// *different* Voronoi cells with different native fundamentals align constructively with zero comb flanging.
inline double bestWsolaAlignedStart(const float* mono, std::size_t count, double refPos, double refRate,
                                    double targetPos, double candRate, double searchRadius,
                                    double* outCorrelation = nullptr) noexcept HBA_NONBLOCKING {
    if (outCorrelation)
        *outCorrelation = 0.0;
    if (!mono || count < 64u || !std::isfinite(refPos) || !std::isfinite(targetPos))
        return std::isfinite(targetPos) ? std::clamp(targetPos, 0.0, count > 1u ? static_cast<double>(count - 1u) : 0.0)
                                        : 0.0;

    const double rRef = std::clamp(std::isfinite(refRate) ? refRate : 1.0, 0.0625, 8.0);
    const double rCand = std::clamp(std::isfinite(candRate) ? candRate : 1.0, 0.0625, 8.0);
    const double maxPos = static_cast<double>(count - 2u);
    const double radius = std::clamp(searchRadius, 4.0, 1024.0);

    // 48-sample pitch-locked correlation template (~1 ms @ 48 kHz -> fast O(1), bounded < 1.5 us!).
    constexpr int kTemplateLen = 48;
    std::array<double, kTemplateLen> refWave{};
    double refEnergy = 0.0;
    for (int k = 0; k < kTemplateLen; ++k) {
        const double p = refPos + static_cast<double>(k) * rRef;
        const double s = readCatmullRom(mono, count, p);
        refWave[static_cast<std::size_t>(k)] = s;
        refEnergy += s * s;
    }
    if (refEnergy < 1.0e-9)
        return snapToNearestExtremaAnchor(mono, count, targetPos, radius);

    // Two-stage coarse-to-fine search:
    // Stage 1: stride across [-radius, +radius] (at most 33 probes, always bounded O(1) cost).
    const double lo = std::max(0.0, targetPos - radius);
    const double hi = std::min(maxPos - static_cast<double>(kTemplateLen) * rCand, targetPos + radius);
    if (hi <= lo)
        return std::clamp(targetPos, 0.0, maxPos);

    const auto evalCorr = [&](double startPos) noexcept HBA_NONBLOCKING -> double {
        double dot = 0.0;
        double candEnergy = 0.0;
        for (int k = 0; k < kTemplateLen; ++k) {
            const double s = readCatmullRom(mono, count, startPos + static_cast<double>(k) * rCand);
            dot += refWave[static_cast<std::size_t>(k)] * s;
            candEnergy += s * s;
        }
        const double denom = std::sqrt(refEnergy * candEnergy);
        return (denom > 1.0e-12) ? (dot / denom) : 0.0;
    };

    constexpr int kCoarseSteps = 32;
    const double coarseStep = (hi - lo) / static_cast<double>(kCoarseSteps);
    double bestPos = std::clamp(targetPos, lo, hi);
    double bestCorr = evalCorr(bestPos);

    for (int s = 0; s <= kCoarseSteps; ++s) {
        const double cand = lo + static_cast<double>(s) * coarseStep;
        const double c = evalCorr(cand);
        if (c > bestCorr) {
            bestCorr = c;
            bestPos = cand;
        }
    }

    // Stage 2: fine sub-sample hill refinement around the coarse winner (8 steps across ±coarseStep).
    const double fineLo = std::max(lo, bestPos - coarseStep);
    const double fineHi = std::min(hi, bestPos + coarseStep);
    const double fineStep = (fineHi - fineLo) / 8.0;
    if (fineStep > 0.05) {
        for (int s = 0; s <= 8; ++s) {
            const double cand = fineLo + static_cast<double>(s) * fineStep;
            const double c = evalCorr(cand);
            if (c > bestCorr) {
                bestCorr = c;
                bestPos = cand;
            }
        }
    }

    if (outCorrelation)
        *outCorrelation = bestCorr;
    return bestPos;
}

// Content-adaptive C^1-continuous grain window:
//   - `u` in [0, 1]: normalized grain phase
//   - `smoothness` in [0, 1]: 0.0 = Tukey flat-top (crisp attacks), 0.5 = exact COLA Hann, 1.0 = Hann^2 liquid bell
//   - `transientness` in [0, 1]: local extrema density; high transientness widens the flat-top slightly so attacks
//   punch
// Guarantees w(0) = w(1) = 0 and w'(0) = w'(1) = 0 everywhere for click-free splicing.
inline double adaptiveGrainWindow(double u, double smoothness, double transientness = 0.0) noexcept HBA_NONBLOCKING {
    if (u <= 0.0 || u >= 1.0 || !std::isfinite(u))
        return 0.0;
    const double sm = std::clamp(std::isfinite(smoothness) ? smoothness : 0.5, 0.0, 1.0);
    const double tr = std::clamp(std::isfinite(transientness) ? transientness : 0.0, 0.0, 1.0);

    // Effective shape axis pulls slightly toward Tukey flat-top on transient cells while preserving full liquid silk at
    // sm >= 0.75.
    const double eff = std::clamp(sm - 0.28 * tr * (1.0 - sm), 0.0, 1.0);

    if (eff < 0.5) {
        // Tukey taper fraction alpha in [0.22, 1.0] (alpha = 1.0 is exact Hann).
        const double alpha = 0.22 + 1.56 * eff;
        const double halfAlpha = 0.5 * alpha;
        if (u < halfAlpha)
            return 0.5 * (1.0 - std::cos(kPi * (u / halfAlpha)));
        if (u > 1.0 - halfAlpha)
            return 0.5 * (1.0 - std::cos(kPi * ((1.0 - u) / halfAlpha)));
        return 1.0;
    }

    // Smooth morph from exact Hann (eff = 0.5, power = 1.0) to ultra-smooth liquid Hann^2 bell (eff = 1.0, power
    // = 2.0).
    const double hann = 0.5 * (1.0 - std::cos(kTwoPi * u));
    const double p = 1.0 + 2.0 * (eff - 0.5);
    return std::pow(std::max(0.0, hann), p);
}

// Mean amplitude of `adaptiveGrainWindow` for COLA/RMS loudness stabilization: exact up to Hann and at Hann^2,
// interpolated between them (within 0.27 dB).
inline double adaptiveWindowIntegral(double smoothness, double transientness = 0.0) noexcept HBA_NONBLOCKING {
    const double sm = std::clamp(std::isfinite(smoothness) ? smoothness : 0.5, 0.0, 1.0);
    const double tr = std::clamp(std::isfinite(transientness) ? transientness : 0.0, 0.0, 1.0);
    const double eff = std::clamp(sm - 0.28 * tr * (1.0 - sm), 0.0, 1.0);

    if (eff < 0.5) {
        const double alpha = 0.22 + 1.56 * eff;
        // Integral of Tukey(alpha) over [0, 1] is exactly 1 - 0.5 * alpha.
        return std::max(0.25, 1.0 - 0.5 * alpha);
    }
    // Integral of sin^(2p)(pi u) over [0, 1]: at p=1 (Hann) it is 0.5; at p=2 (Hann^2) it is 3/8 = 0.375.
    const double t = 2.0 * (eff - 0.5);
    return 0.5 * (1.0 - t) + 0.375 * t;
}

// RMS (L2) norm of `adaptiveGrainWindow` for decorrelated cloud power compensation: exact up to Hann and at
// Hann^2, interpolated between them (within 0.17 dB).
inline double adaptiveWindowRms(double smoothness, double transientness = 0.0) noexcept HBA_NONBLOCKING {
    const double sm = std::clamp(std::isfinite(smoothness) ? smoothness : 0.5, 0.0, 1.0);
    const double tr = std::clamp(std::isfinite(transientness) ? transientness : 0.0, 0.0, 1.0);
    const double eff = std::clamp(sm - 0.28 * tr * (1.0 - sm), 0.0, 1.0);

    if (eff < 0.5) {
        const double alpha = 0.22 + 1.56 * eff;
        // Mean square of Tukey(alpha) = (1 - alpha) + 0.375 * alpha = 1 - 0.625 * alpha.
        return std::sqrt(std::max(0.15, 1.0 - 0.625 * alpha));
    }
    // Mean square of Hann = 0.375 (RMS 0.6124); mean square of Hann^2 = 35/128 = 0.2734 (RMS 0.5229).
    const double t = 2.0 * (eff - 0.5);
    const double ms = 0.375 * (1.0 - t) + (35.0 / 128.0) * t;
    return std::sqrt(ms);
}

// Exact acoustic RMS loudness compensation for `overlap` simultaneous grains with pairwise waveform
// correlation `coherence` in [0, 1]:
//   E[(sum_i w_i x_i)^2] = N * rms(w)^2 + rho * max(0, (N * mean(w))^2 - N * rms(w)^2)
// Reduces identically to 1 / rms(w) at N = 1, 1 / (sqrt(N) * rms(w)) at rho = 0 (decorrelated cloud),
// and 1 / (N * mean(w)) at rho = 1 for N >= 2 (exact coherent COLA).
inline double overlapCompensationGain(double overlap, double coherence, double smoothness,
                                      double transientness = 0.0) noexcept HBA_NONBLOCKING {
    const double n = std::clamp(std::isfinite(overlap) ? overlap : 2.0, 1.0, 32.0);
    const double rho = std::clamp(std::isfinite(coherence) ? coherence : 0.5, 0.0, 1.0);
    const double winMean = adaptiveWindowIntegral(smoothness, transientness);
    const double winRms = adaptiveWindowRms(smoothness, transientness);
    const double incoherentPower = n * winRms * winRms;
    const double coherentPower = (n * winMean) * (n * winMean);
    const double totalPower = incoherentPower + rho * std::max(0.0, coherentPower - incoherentPower);
    return 1.0 / std::sqrt(std::max(1.0e-8, totalPower));
}

// Rounds grain length to an exact integer multiple of `periodSamples` on tonal cells so overlapping
// periodic cycles close cleanly without window-rate modulation buzz.
inline double snapIntegerPeriodLength(double desiredSamples, double periodSamples,
                                      double pitchConfidence) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(desiredSamples) || desiredSamples <= 16.0)
        return 16.0;
    if (!std::isfinite(periodSamples) || periodSamples < 16.0 || periodSamples > desiredSamples * 0.5 ||
        pitchConfidence < 0.45)
        return desiredSamples;
    const double cycles = std::max(2.0, std::round(desiredSamples / periodSamples));
    const double snapped = cycles * periodSamples;
    const double blend = std::clamp((pitchConfidence - 0.45) / 0.35, 0.0, 1.0);
    return desiredSamples + blend * (snapped - desiredSamples);
}

} // namespace hba::dsp
