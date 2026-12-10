// SPDX-License-Identifier: GPL-3.0-or-later
// Closed-form Schroeder/Peak-Min crest-factor phase solvers, discrete nonlinear
// Twin-T analog drum resonator, and analytical DC-cancelled asymmetric waveshaper.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp {

// Closed-form Schroeder (1970) low-crest phases for a COSINE-basis harmonic sum
//   y(theta) = sum_{k=0}^{N-1} amps[k] * cos((k+1) * theta + ph[k]),
// with basePhaseRad added to every partial. Schroeder's rule is a heuristic (best for flat-ish spectra),
// and it is not valid as-is in a sine basis: a uniform 90-degree shift is not a time shift, so the
// same phases under sin() give a different waveform. Sine-basis callers want schroederPhasesSine().
template <std::size_t N>
inline std::array<double, N> schroederPhases(const std::array<double, N>& amps,
                                             double basePhaseRad = 0.0) noexcept HBA_NONBLOCKING {
    std::array<double, N> phases{};
    if constexpr (N == 0)
        return phases;

    double totalPower = 0.0;
    for (std::size_t i = 0; i < N; ++i)
        totalPower += amps[i] * amps[i];

    phases[0] = basePhaseRad;
    if (totalPower <= 1.0e-15) {
        for (std::size_t i = 1; i < N; ++i)
            phases[i] = basePhaseRad;
        return phases;
    }

    const double invPower = 1.0 / totalPower;
    for (std::size_t k = 1; k < N; ++k) {
        double sum = 0.0;
        for (std::size_t j = 0; j < k; ++j)
            sum += static_cast<double>(k - j) * (amps[j] * amps[j] * invPower);
        phases[k] = basePhaseRad - kTwoPi * sum;
    }
    return phases;
}

namespace detail {
// Power-of-two grid of at least `minimum` points and at least 4 per period of the highest of N partials.
template <std::size_t N> constexpr int crestGrid(std::size_t minimum) noexcept {
    std::size_t samples = minimum;
    while (samples < 4 * N)
        samples *= 2;
    return static_cast<int>(samples);
}
// Grid optimizeCrestPhases searches on (64 points for N <= 16).
template <std::size_t N> constexpr int crestSearchGrid() noexcept { return crestGrid<N>(64); }
// Grid peaks are measured and compared on: >= 256 points, so between grid points the continuous peak
// exceeds the measured one by at most about 1 / cos(pi * N / grid) (0.3% for N = 6).
template <std::size_t N> constexpr int crestCheckGrid() noexcept { return crestGrid<N>(256); }
} // namespace detail

// Peak |y| of the sine-basis sum y(theta) = sum_k amps[k] * sin((k+1) * theta + phases[k]) over a
// uniform grid of detail::crestCheckGrid<N>() points per fundamental period.
template <std::size_t N>
inline double harmonicPeakSine(const std::array<double, N>& amps,
                               const std::array<double, N>& phases) noexcept HBA_NONBLOCKING {
    constexpr int kSamples = detail::crestCheckGrid<N>();
    // y = Im(sum_k c_k z^(k+1)) with c_k = amps[k] * e^(i phases[k]) and z = e^(i theta).
    std::array<double, N> cRe{};
    std::array<double, N> cIm{};
    for (std::size_t k = 0; k < N; ++k) {
        cRe[k] = amps[k] * std::cos(phases[k]);
        cIm[k] = amps[k] * std::sin(phases[k]);
    }
    double peak = 0.0;
    for (int s = 0; s < kSamples; ++s) {
        const double theta = kTwoPi * static_cast<double>(s) / static_cast<double>(kSamples);
        const double zRe = std::cos(theta);
        const double zIm = std::sin(theta);
        double wRe = zRe;
        double wIm = zIm;
        double y = 0.0;
        for (std::size_t k = 0; k < N; ++k) {
            y += cRe[k] * wIm + cIm[k] * wRe;
            const double nextRe = wRe * zRe - wIm * zIm;
            wIm = wRe * zIm + wIm * zRe;
            wRe = nextRe;
        }
        peak = std::max(peak, std::abs(y));
    }
    return peak;
}

// Schroeder phases for a SINE-basis sum y(theta) = sum_k amps[k] * sin((k+1) * theta + ph[k]) with the
// fundamental pinned at ph[0] = basePhaseRad. This is the cosine-basis Schroeder waveform (amps as
// given, ph[0] = 0) shifted in time so its fundamental starts at basePhaseRad, so its crest factor is
// exactly Schroeder's.
template <std::size_t N>
inline std::array<double, N> schroederPhasesSine(const std::array<double, N>& amps,
                                                 double basePhaseRad = 0.0) noexcept HBA_NONBLOCKING {
    // sin(x + pi/2) = cos(x); then delay by tau = basePhaseRad - pi/2 so partial k gains (k+1) * tau.
    std::array<double, N> phases = schroederPhases(amps, 0.0);
    const double tau = basePhaseRad - 0.5 * kPi;
    for (std::size_t k = 0; k < N; ++k) {
        const double ph = phases[k] + 0.5 * kPi + static_cast<double>(k + 1) * tau;
        phases[k] = ph - kTwoPi * std::floor(ph / kTwoPi);
    }
    if constexpr (N > 0)
        phases[0] = basePhaseRad;
    return phases;
}

// Sine-basis Schroeder phases, unless plain zero phase (every partial at basePhaseRad) already has
// the lower peak on the true waveform, in which case those are returned. Schroeder's rule is a
// heuristic and loses to zero phase on many sparse or steeply tilted spectra; this never does.
template <std::size_t N>
inline std::array<double, N> schroederOrZeroPhasesSine(const std::array<double, N>& amps,
                                                       double basePhaseRad = 0.0) noexcept HBA_NONBLOCKING {
    std::array<double, N> zero{};
    for (auto& x : zero)
        x = basePhaseRad;
    const auto schroeder = schroederPhasesSine(amps, basePhaseRad);
    return harmonicPeakSine(amps, schroeder) < harmonicPeakSine(amps, zero) ? schroeder : zero;
}

// Peak-Min harmonic phase solver for sine-basis additive oscillators:
//   y(theta) = sum_{k=0}^{N-1} amps[k] * sin((k+1) * theta + ph[k])
// Seeds zero phase, Schroeder, a quadrature variant of it and Newman, then runs 2 deterministic passes of
// coordinate angle refinement (fundamental locked at basePhaseRad) on detail::crestSearchGrid<N>().
// A fast heuristic, not a global optimum. The guarantee is checked, not assumed: the result is
// returned only if its peak on the finer detail::crestCheckGrid<N>() (>= 256 points) is no higher
// than zero phase's, otherwise zero phase is returned. Between check-grid points the continuous
// peak can still exceed that by about 1 / cos(pi * N / grid) at most (0.3% for N = 6).
template <std::size_t N>
inline std::array<double, N> optimizeCrestPhases(const std::array<double, N>& amps,
                                                 double basePhaseRad = 0.0) noexcept HBA_NONBLOCKING {
    constexpr int kSamples = detail::crestSearchGrid<N>();
    constexpr int kMask = kSamples - 1;

    // Precompute the unit circle once; sin((k+1)*th + ph) = sin_tbl*cos(ph) + cos_tbl*sin(ph).
    std::array<double, kSamples> sinTbl{};
    std::array<double, kSamples> cosTbl{};
    for (int s = 0; s < kSamples; ++s) {
        const double th = kTwoPi * (static_cast<double>(s) / static_cast<double>(kSamples));
        sinTbl[static_cast<std::size_t>(s)] = std::sin(th);
        cosTbl[static_cast<std::size_t>(s)] = std::cos(th);
    }

    const auto evalSum = [&](const std::array<double, N>& ph,
                             std::array<double, kSamples>& wave) noexcept HBA_NONBLOCKING -> double {
        for (auto& x : wave)
            x = 0.0;
        for (std::size_t k = 0; k < N; ++k) {
            if (std::abs(amps[k]) <= 1.0e-9)
                continue;
            const double ac = amps[k] * std::cos(ph[k]);
            const double as = amps[k] * std::sin(ph[k]);
            const int step = static_cast<int>(k + 1);
            for (int s = 0; s < kSamples; ++s) {
                const auto idx = static_cast<std::size_t>((step * s) & kMask);
                wave[static_cast<std::size_t>(s)] += ac * sinTbl[idx] + as * cosTbl[idx];
            }
        }
        double pk = 0.0;
        for (double y : wave)
            pk = std::max(pk, std::abs(y));
        return pk;
    };

    std::array<double, N> best{};
    for (std::size_t k = 0; k < N; ++k)
        best[k] = basePhaseRad;
    std::array<double, kSamples> bestWave{};
    double bestPeak = evalSum(best, bestWave);

    std::array<double, kSamples> candWave{};
    const auto consider = [&](const std::array<double, N>& cand) noexcept HBA_NONBLOCKING {
        const double pk = evalSum(cand, candWave);
        if (pk < bestPeak) {
            bestPeak = pk;
            best = cand;
            bestWave = candWave;
        }
    };

    // Seed candidates: Schroeder's phases as given, the same with partials 2..N advanced 90 degrees, and Newman
    const auto schr = schroederPhases(amps, basePhaseRad);
    consider(schr);
    if constexpr (N > 1) {
        std::array<double, N> schrCos = schr;
        for (std::size_t k = 1; k < N; ++k)
            schrCos[k] += kPi * 0.5;
        consider(schrCos);

        std::array<double, N> newman{};
        newman[0] = basePhaseRad;
        for (std::size_t k = 1; k < N; ++k)
            newman[k] = basePhaseRad + kPi * static_cast<double>((k + 1) * k) / static_cast<double>(N);
        consider(newman);

        // 2 passes of deterministic coordinate refinement over harmonics k = 1..N-1 (locking fundamental k = 0!)
        constexpr int kSteps = 12;
        std::array<double, kSamples> rest{};
        for (int pass = 0; pass < 2; ++pass) {
            const double span = (pass == 0) ? kTwoPi : (kTwoPi / static_cast<double>(kSteps));
            for (std::size_t k = 1; k < N; ++k) {
                if (std::abs(amps[k]) <= 1.0e-6)
                    continue;
                const double center = best[k];
                const int step = static_cast<int>(k + 1);
                const double oldAc = amps[k] * std::cos(center);
                const double oldAs = amps[k] * std::sin(center);
                for (int s = 0; s < kSamples; ++s) {
                    const auto idx = static_cast<std::size_t>((step * s) & kMask);
                    rest[static_cast<std::size_t>(s)] =
                        bestWave[static_cast<std::size_t>(s)] - (oldAc * sinTbl[idx] + oldAs * cosTbl[idx]);
                }

                double bestAngle = center;
                for (int st = 0; st < kSteps; ++st) {
                    const double delta = (pass == 0)
                                             ? (span * static_cast<double>(st) / static_cast<double>(kSteps))
                                             : (span * (static_cast<double>(st) / static_cast<double>(kSteps) - 0.5));
                    const double candAngle = center + delta;
                    const double ac = amps[k] * std::cos(candAngle);
                    const double as = amps[k] * std::sin(candAngle);
                    double pk = 0.0;
                    for (int s = 0; s < kSamples; ++s) {
                        const auto idx = static_cast<std::size_t>((step * s) & kMask);
                        pk = std::max(
                            pk, std::abs(rest[static_cast<std::size_t>(s)] + ac * sinTbl[idx] + as * cosTbl[idx]));
                    }
                    if (pk < bestPeak) {
                        bestPeak = pk;
                        bestAngle = candAngle;
                    }
                }
                best[k] = bestAngle;
                const double newAc = amps[k] * std::cos(bestAngle);
                const double newAs = amps[k] * std::sin(bestAngle);
                for (int s = 0; s < kSamples; ++s) {
                    const auto idx = static_cast<std::size_t>((step * s) & kMask);
                    bestWave[static_cast<std::size_t>(s)] =
                        rest[static_cast<std::size_t>(s)] + newAc * sinTbl[idx] + newAs * cosTbl[idx];
                }
            }
        }
    }

    std::array<double, N> zero{};
    for (auto& x : zero)
        x = basePhaseRad;
    return harmonicPeakSine(amps, best) <= harmonicPeakSine(amps, zero) ? best : zero;
}

// Nonlinear discrete-time Bridged-T analog drum resonator (TR-808 / Nord Drum style).
// Uses a coupled 2-state damped harmonic oscillator with soft diode-bridge saturation
// in the feedback loop so velocity organically tightens and warms the low end.
class TwinTResonator {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        fs_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        cachedFreq_ = -1.0;
        cachedDecay_ = -1.0;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        y1_ = 0.0;
        y2_ = 0.0;
    }

    void trigger(double velocity, double startPhaseRad = 0.0) noexcept HBA_NONBLOCKING {
        const double v = std::clamp(velocity, 0.05, 1.5);
        // Seed initial state cleanly along requested phase so sample-0 onset is deterministic
        y1_ = v * std::sin(startPhaseRad);
        y2_ = v * std::cos(startPhaseRad);
    }

    // Advance one sample at instantaneous `freqHz` (clamped to 18 Hz .. 0.42 fs), exponential decay time
    // constant `decaySec` (at least 15 ms), and `analogDrive` [0..1].
    double process(double freqHz, double decaySec, double analogDrive) noexcept HBA_NONBLOCKING {
        const double f = std::clamp(freqHz, 18.0, 0.42 * fs_);
        const double tau = std::max(0.015, decaySec);
        if (tau != cachedDecay_) {
            cachedDecay_ = tau;
            cachedR_ = std::exp(-1.0 / (tau * fs_));
        }
        if (f != cachedFreq_) {
            cachedFreq_ = f;
            const double w = kTwoPi * f / fs_;
            cachedCos_ = std::cos(w);
            cachedSin_ = std::sin(w);
        }

        // Coupled-form damped rotation (unconditionally stable under rapid pitch sweeps!)
        double nextY1 = cachedR_ * (cachedCos_ * y1_ + cachedSin_ * y2_);
        double nextY2 = cachedR_ * (-cachedSin_ * y1_ + cachedCos_ * y2_);

        // Soft diode-bridge feedback nonlinearity
        const double drv = std::clamp(analogDrive, 0.0, 1.0);
        if (drv > 1.0e-5) {
            const double k = 1.0 + 1.6 * drv;
            nextY1 = (1.0 - 0.18 * drv) * nextY1 + (0.18 * drv) * (std::tanh(k * nextY1) / k);
        }
        y1_ = nextY1;
        y2_ = nextY2;
        return y1_;
    }

  private:
    double fs_ = 48000.0;
    double y1_ = 0.0;
    double y2_ = 0.0;
    double cachedFreq_ = -1.0;
    double cachedDecay_ = -1.0;
    double cachedR_ = 1.0;
    double cachedCos_ = 1.0;
    double cachedSin_ = 0.0;
};

// Analytical DC bias for f(x) = tanh(x + a * x^2) driven by x = envAmp * sin(theta),
// computed via 32-point spectral midpoint quadrature using quarter-wave symmetry.
inline double analyticAsymDcOffset(double asym, double envAmp) noexcept HBA_NONBLOCKING {
    const double a = std::clamp(asym, -0.48, 0.48);
    if (std::abs(a) < 1.0e-6 || envAmp < 1.0e-6)
        return 0.0;

    // Quarter-wave sin((2m + 1) * pi / 32) for m = 0..7 -> exact 32-point periodic integral
    constexpr std::array<double, 8> kSin32{
        0.09801714032956060, 0.29028467725446233, 0.47139673682599765, 0.63439328416364550,
        0.77301045336273696, 0.88192126434835503, 0.95694033573220886, 0.99518472667219689,
    };
    double dc = 0.0;
    for (double s : kSin32) {
        const double u = envAmp * s;
        const double au2 = a * u * u;
        dc += std::tanh(u + au2) + std::tanh(-u + au2);
    }
    return dc * (1.0 / 16.0);
}

// Evaluates f(x) - dc with a precomputed DC bias (avoids recomputing DC inside oversampling loops).
inline double analyticAsymShapeWithDc(double x, double asym, double dcOffset) noexcept HBA_NONBLOCKING {
    const double a = std::clamp(asym, -0.48, 0.48);
    return std::tanh(x + a * x * x) - dcOffset;
}

} // namespace hba::dsp
