// SPDX-License-Identifier: GPL-3.0-or-later
// Shared real-time nonlinear modulation and spatial acoustics primitives:
//   - CubicDelayLine: power-of-two fractional delay line with 4-point Catmull-Rom interpolation.
//   - EspBusSaturator: unity-slope asymmetric soft saturator with DC blocker for feedback buses.
//   - PhaserBank12: 4/6/8/12-stage asymmetric zero-delay-feedback TPT allpass phaser with bipolar
//     feedback and exact analytical complex frequency response up to Nyquist.
//   - TunableCavity3Band: 3-band resonant acoustic cavity/cone model (264 Hz / 736 Hz / 6332 Hz
//     reference voicing) built on TPT SVFs with exact analytical complex frequency response.
//   - VanDerPolOscFilter: semi-implicit bounded discrete Van der Pol nonlinear oscillator-filter
//     for self-exciting harmonic entrainment and resonant relaxation waveshaping.
//   - DopplerOrbit3D: binaural 3D orbital source acoustics with ear-pair propagation delay,
//     inverse-distance attenuation, air absorption, and analytical Doppler shift prediction.
//
// Zero-allocation on all audio-path methods and [[clang::nonblocking]] clean.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace hba::dsp {

// Power-of-two circular delay line with 4-point Catmull-Rom cubic fractional interpolation.
// prepare() allocates off the audio thread; clear(), write(), and read() are real-time safe.
class CubicDelayLine {
  public:
    void prepare(std::size_t maxDelaySamples) {
        std::size_t cap = 64u;
        const std::size_t needed = std::max<std::size_t>(maxDelaySamples + 8u, 16u);
        while (cap < needed)
            cap <<= 1u;
        buffer_.assign(cap, 0.0);
        mask_ = cap - 1u;
        maxDelay_ = static_cast<double>(cap - 4u);
        writePos_ = 0u;
    }

    void clear() noexcept HBA_NONBLOCKING {
        for (auto& s : buffer_)
            s = 0.0;
        writePos_ = 0u;
    }

    double maxDelaySamples() const noexcept HBA_NONBLOCKING { return maxDelay_; }

    void write(double x) noexcept HBA_NONBLOCKING {
        if (buffer_.empty())
            return;
        writePos_ = (writePos_ + 1u) & mask_;
        buffer_[writePos_] = std::isfinite(x) ? x : 0.0;
    }

    // Reads `delaySamples` behind the most recently written sample (minimum 1.0 for 4-point tap).
    double read(double delaySamples) const noexcept HBA_NONBLOCKING {
        if (buffer_.empty())
            return 0.0;
        const double d = std::isfinite(delaySamples) ? std::clamp(delaySamples, 1.0, maxDelay_) : 1.0;
        const double iFloor = std::floor(d);
        const auto iDelay = static_cast<std::size_t>(iFloor);
        const double frac = d - iFloor;

        const std::size_t idx0 = (writePos_ - iDelay + 1u) & mask_;
        const std::size_t idx1 = (writePos_ - iDelay) & mask_;
        const std::size_t idx2 = (writePos_ - iDelay - 1u) & mask_;
        const std::size_t idx3 = (writePos_ - iDelay - 2u) & mask_;

        const double y0 = buffer_[idx0];
        const double y1 = buffer_[idx1];
        const double y2 = buffer_[idx2];
        const double y3 = buffer_[idx3];

        // 4-point Catmull-Rom cubic polynomial through y1 (frac=0) and y2 (frac=1).
        const double c0 = y1;
        const double c1 = 0.5 * (y2 - y0);
        const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
        const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

  private:
    std::vector<double> buffer_;
    std::size_t mask_ = 0u;
    std::size_t writePos_ = 0u;
    double maxDelay_ = 1.0;
};

// Unity-slope asymmetric feedback-bus saturator with integrated DC blocker.
// Preserves exact small-signal slope f'(0) == 1 while smoothly bounding cross-feedback buses.
class EspBusSaturator {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        dc_.prepare(5.0, sampleRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING { dc_.reset(); }

    static double transfer(double x, double ceiling = 1.6, double asymmetry = 0.14) noexcept HBA_NONBLOCKING {
        if (!std::isfinite(x))
            return 0.0;
        const double c = std::isfinite(ceiling) ? std::max(ceiling, 0.1) : 1.6;
        const double a = std::isfinite(asymmetry) ? std::clamp(asymmetry, -0.35, 0.35) : 0.14;
        const double invC = 1.0 / c;
        const double xNorm = x * invC;
        const double biased = xNorm + a * (xNorm * xNorm) / (1.0 + xNorm * xNorm);
        return c * std::tanh(biased);
    }

    double process(double x, double ceiling = 1.6, double asymmetry = 0.14) noexcept HBA_NONBLOCKING {
        return dc_.process(transfer(x, ceiling, asymmetry));
    }

  private:
    DcBlocker dc_;
};

// Asymmetric 4/6/8/12-stage zero-delay-feedback TPT allpass phaser with bipolar feedback.
// Negative feedback scoops harmonics between notches; positive feedback sharpens resonant peaks.
class PhaserBank12 {
  public:
    static constexpr int kMaxStages = 12;
    // Asymmetric non-harmonic octave offsets spanning [-1, +1] for rich staggered notch clusters.
    static constexpr std::array<double, kMaxStages> kStageOffsets{-1.00, -0.78, -0.59, -0.41, -0.23, -0.07,
                                                                  0.09,  0.27,  0.44,  0.63,  0.81,  1.00};

    struct Coefs {
        std::array<double, kMaxStages> c{};
        std::array<double, kMaxStages> stageHz{};
        int stages = 12;
        double feedback = 0.0;
        double wetMix = 1.0;
        double normGain = 1.0;

        static int snapStages(int requested) noexcept HBA_NONBLOCKING {
            if (requested <= 4)
                return 4;
            if (requested <= 6)
                return 6;
            if (requested <= 8)
                return 8;
            return 12;
        }

        static Coefs make(double centerHz, double spread01, int stagesIn, double feedbackBipolar, double wetMix01,
                          double sampleRate) noexcept HBA_NONBLOCKING {
            const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
            const double maxHz = 0.44 * sr;
            const double center = std::isfinite(centerHz) ? std::clamp(centerHz, 25.0, maxHz) : 600.0;
            const double spread = std::isfinite(spread01) ? std::clamp(spread01, 0.0, 1.0) : 0.35;
            const double fb = std::isfinite(feedbackBipolar) ? std::clamp(feedbackBipolar, -0.92, 0.92) : 0.0;
            const double mix = std::isfinite(wetMix01) ? std::clamp(wetMix01, 0.0, 1.0) : 1.0;

            Coefs out{};
            out.stages = snapStages(stagesIn);
            out.feedback = fb;
            out.wetMix = mix;
            out.normGain = 1.0 - 0.55 * std::max(0.0, fb);

            const double spanOct = 1.65 * spread;
            for (int i = 0; i < out.stages; ++i) {
                const std::size_t idx =
                    out.stages == kMaxStages
                        ? static_cast<std::size_t>(i)
                        : static_cast<std::size_t>((i * (kMaxStages - 1)) / std::max(out.stages - 1, 1));
                const double f = std::clamp(center * std::exp2(spanOct * kStageOffsets[idx]), 20.0, maxHz);
                out.stageHz[static_cast<std::size_t>(i)] = f;
                const double t = std::tan(kPi * f / sr);
                out.c[static_cast<std::size_t>(i)] = std::clamp((1.0 - t) / (1.0 + t), -0.9999, 0.9999);
            }
            return out;
        }
    };

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : state_)
            x = 0.0;
        lastStages_ = 0;
    }

    double process(double x, const Coefs& coefs) noexcept HBA_NONBLOCKING {
        const double u = std::isfinite(x) ? x : 0.0;
        const int n = coefs.stages;
        if (n != lastStages_) {
            for (int i = n; i < kMaxStages; ++i)
                state_[static_cast<std::size_t>(i)] = 0.0;
            lastStages_ = n;
        }

        // Solve exact zero-delay feedback input w = u + fb * A(w) in closed form.
        double sZero = 0.0;
        double g0 = 1.0;
        for (int i = 0; i < n; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const double ck = coefs.c[ui];
            sZero = -ck * sZero + state_[ui];
            g0 *= -ck;
        }
        const double denom = 1.0 - coefs.feedback * g0;
        const double yAp = (g0 * u + sZero) / (std::abs(denom) > 1.0e-9 ? denom : 1.0);
        const double w = u + coefs.feedback * yAp;

        double sig = w;
        for (int i = 0; i < n; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const double ck = coefs.c[ui];
            const double y = -ck * sig + state_[ui];
            state_[ui] = sig + ck * y;
            sig = y;
        }

        const double phaserWet = 0.5 * (w + sig) * coefs.normGain;
        return (1.0 - coefs.wetMix) * u + coefs.wetMix * phaserWet;
    }

    static std::complex<double> complexResponse(double hz, const Coefs& coefs, double sampleRate) noexcept {
        const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        const double f = std::clamp(hz, 1.0e-3, 0.499999 * sr);
        const double tanW = std::tan(kPi * f / sr);
        std::complex<double> a{1.0, 0.0};
        for (int i = 0; i < coefs.stages; ++i) {
            const double fk = coefs.stageHz[static_cast<std::size_t>(i)];
            const double r = tanW / std::max(std::tan(kPi * fk / sr), 1.0e-12);
            a *= std::complex<double>(1.0, -r) / std::complex<double>(1.0, r);
        }
        const std::complex<double> phaserWet = (0.5 * (1.0 + a) / (1.0 - coefs.feedback * a)) * coefs.normGain;
        return (1.0 - coefs.wetMix) + coefs.wetMix * phaserWet;
    }

    static double magnitudeDb(double hz, const Coefs& coefs, double sampleRate) noexcept {
        return 20.0 * std::log10(std::max(std::abs(complexResponse(hz, coefs, sampleRate)), 1.0e-6));
    }

  private:
    std::array<double, kMaxStages> state_{};
    int lastStages_ = 0;
};

// 3-band resonant acoustic cavity & cone model anchored on 264 Hz HPF / 736 Hz cavity peak / 6332 Hz LPF.
class TunableCavity3Band {
  public:
    static constexpr double kRefLowHz = 264.0;
    static constexpr double kRefMidHz = 736.0;
    static constexpr double kRefHighHz = 6332.0;

    struct Coefs {
        double lowHz = kRefLowHz;
        double midHz = kRefMidHz;
        double highHz = kRefHighHz;
        double lowQ = kButterworthQ;
        double midQ = 2.0;
        double highQ = kButterworthQ;
        double midPeakGain = 2.0;
        double depth = 1.0;
        double trimGain = 1.0;
        SvfCoefs low{};
        SvfCoefs mid{};
        SvfCoefs high{};

        // scale in [0.25, 3.0] shifts the entire enclosure proportionally; resonance01 in [0, 1]
        // accentuates the cavity peak and cone edge; tone01 in [0, 1] opens or darkens the cone LPF.
        static Coefs make(double scale, double resonance01, double tone01, double depth01,
                          double sampleRate) noexcept HBA_NONBLOCKING {
            const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
            const double sc = std::isfinite(scale) ? std::clamp(scale, 0.25, 3.0) : 1.0;
            const double res = std::isfinite(resonance01) ? std::clamp(resonance01, 0.0, 1.0) : 0.45;
            const double tone = std::isfinite(tone01) ? std::clamp(tone01, 0.0, 1.0) : 0.5;
            const double dep = std::isfinite(depth01) ? std::clamp(depth01, 0.0, 1.0) : 1.0;

            Coefs out{};
            out.lowHz = std::clamp(kRefLowHz * sc * (1.20 - 0.40 * tone), 35.0, 0.35 * sr);
            out.midHz = std::clamp(kRefMidHz * sc, 90.0, 0.40 * sr);
            out.highHz = std::clamp(kRefHighHz * sc * (0.45 + 1.10 * tone), 600.0, 0.45 * sr);
            out.lowQ = kButterworthQ + 0.55 * res;
            out.midQ = 0.95 + 5.25 * res * res;
            out.highQ = kButterworthQ + 1.15 * res;
            out.midPeakGain = dbToGain(2.0 + 11.0 * res);
            out.depth = dep;
            // Gentle gain compensation keeps perceived loudness balanced across resonance sweeps.
            out.trimGain = 1.0 / std::sqrt(1.0 + 0.38 * (out.midPeakGain - 1.0));
            out.low = SvfCoefs::make(out.lowHz, out.lowQ, sr);
            out.mid = SvfCoefs::make(out.midHz, out.midQ, sr);
            out.high = SvfCoefs::make(out.highHz, out.highQ, sr);
            return out;
        }
    };

    void reset() noexcept HBA_NONBLOCKING {
        low_.reset();
        mid_.reset();
        high_.reset();
    }

    double process(double x, const Coefs& c) noexcept HBA_NONBLOCKING {
        const double u = std::isfinite(x) ? x : 0.0;
        const double hp = low_.highpass(c.low, u);
        const double bp = mid_.bandpass(c.mid, hp);
        const double peaked = hp + (c.midPeakGain - 1.0) * bp;
        const double lp = high_.lowpass(c.high, peaked) * c.trimGain;
        return (1.0 - c.depth) * u + c.depth * lp;
    }

    static std::complex<double> complexResponse(double hz, const Coefs& c, double sampleRate) noexcept {
        const auto hLow = response::svfHp(hz, c.lowHz, c.lowQ, sampleRate);
        const auto hMid = 1.0 + (c.midPeakGain - 1.0) * response::svfBp(hz, c.midHz, c.midQ, sampleRate);
        const auto hHigh = response::svfLp(hz, c.highHz, c.highQ, sampleRate);
        const auto wet = hLow * hMid * hHigh * c.trimGain;
        return (1.0 - c.depth) + c.depth * wet;
    }

    static double magnitudeDb(double hz, const Coefs& c, double sampleRate) noexcept {
        return 20.0 * std::log10(std::max(std::abs(complexResponse(hz, c, sampleRate)), 1.0e-6));
    }

  private:
    SvfState low_{};
    SvfState mid_{};
    SvfState high_{};
};

// Bounded semi-implicit discrete Van der Pol nonlinear oscillator-filter:
//   x' = w0 * y,   y' = -w0 * x + w0 * [mu * (1 - beta * x^2) - gamma] * y + w0 * drive * u
// Sub-stepped with smooth radial bounding so |x|, |y| stay finite across all frequencies and drives.
class VanDerPolOscFilter {
  public:
    struct Params {
        double freqHz = 320.0;
        double mu = 0.65;    // nonlinear self-excitation [0, 3.0]
        double gamma = 0.35; // passive linear damping [0.06, 2.0]
        double beta = 1.5;   // cubic saturation stiffness (> 0)
        double inputDrive = 1.0;
    };

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        dc_.prepare(8.0, sampleRate_);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        x_ = 0.0;
        y_ = 0.0;
        dc_.reset();
    }

    // Raw deterministic ODE step (no envelope gating) for direct mathematical & limit-cycle tests.
    double processRaw(double u, const Params& p) noexcept HBA_NONBLOCKING {
        const double in = std::isfinite(u) ? std::clamp(u, -8.0, 8.0) : 0.0;
        const double freq = std::clamp(std::isfinite(p.freqHz) ? p.freqHz : 320.0, 20.0, 0.36 * sampleRate_);
        const double mu = std::clamp(std::isfinite(p.mu) ? p.mu : 0.0, 0.0, 3.2);
        const double gamma = std::clamp(std::isfinite(p.gamma) ? p.gamma : 0.35, 0.05, 2.5);
        const double beta = std::clamp(std::isfinite(p.beta) ? p.beta : 1.5, 0.25, 16.0);
        const double drive = std::clamp(std::isfinite(p.inputDrive) ? p.inputDrive : 1.0, 0.0, 6.0);

        const int substeps = std::clamp(static_cast<int>(std::ceil(kTwoPi * freq / (0.35 * sampleRate_))), 2, 8);
        const double h = kTwoPi * freq / (static_cast<double>(substeps) * sampleRate_);
        const double force = drive * in;

        for (int s = 0; s < substeps; ++s) {
            const double damp = std::max(gamma - mu * (1.0 - beta * x_ * x_), -2.4);
            double yNext = 0.0;
            if (damp >= 0.0) {
                yNext = (y_ + h * (force - x_)) / (1.0 + h * damp);
            } else {
                yNext = y_ + h * (force - x_ - damp * y_);
            }
            const double xNext = x_ + h * yNext;

            // C1-smooth radial containment at r = 4 prevents discontinuities under extreme forcing.
            const double r2 = xNext * xNext + yNext * yNext;
            if (r2 > 16.0) {
                const double r = std::sqrt(r2);
                const double rOut = 4.0 + 2.0 * std::tanh((r - 4.0) * 0.5);
                const double scale = rOut / r;
                x_ = xNext * scale;
                y_ = yNext * scale;
            } else {
                x_ = xNext;
                y_ = yNext;
            }
        }
        return dc_.process(std::tanh(0.65 * x_));
    }

    double stateX() const noexcept HBA_NONBLOCKING { return x_; }
    double stateY() const noexcept HBA_NONBLOCKING { return y_; }

  private:
    double sampleRate_ = 48000.0;
    double x_ = 0.0;
    double y_ = 0.0;
    DcBlocker dc_;
};

// Binaural 3D orbital Doppler processor (c = 343 m/s, ear spacing = 0.17 m) with cubic fractional
// propagation delay, inverse-distance attenuation, and air HF absorption.
class DopplerOrbit3D {
  public:
    static constexpr double kSpeedOfSound = 343.0;
    static constexpr double kEarSpacingMeters = 0.17;
    static constexpr double kMaxOrbitMeters = 42.0;

    struct Frame {
        double left = 0.0;
        double right = 0.0;
        double posX = 0.0; // normalized [-1, 1] for UI telemetry
        double posY = 0.0;
        double distNorm = 0.0;
    };

    void prepare(double sampleRate) {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        const auto maxDelay =
            static_cast<std::size_t>(std::ceil((kMaxOrbitMeters + 2.0) / kSpeedOfSound * sampleRate_));
        delayL_.prepare(maxDelay);
        delayR_.prepare(maxDelay);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        delayL_.clear();
        delayR_.clear();
        airL_ = 0.0;
        airR_ = 0.0;
    }

    // Analytical instantaneous Doppler ratio f_obs / f_0 for a radial velocity radialVelMps
    // (positive radial velocity = moving away -> lower pitch).
    static double analyticalPitchRatio(double radialVelMps) noexcept HBA_NONBLOCKING {
        const double v =
            std::isfinite(radialVelMps) ? std::clamp(radialVelMps, -0.5 * kSpeedOfSound, 0.9 * kSpeedOfSound) : 0.0;
        return kSpeedOfSound / (kSpeedOfSound + v);
    }

    // Evaluates ear distances (m) and normalized orbital point at angle `thetaRad`.
    static void orbitGeometry(double thetaRad, double minDistM, double maxDistM, double stereoWidth01, double& distL,
                              double& distR, double& normX, double& normY) noexcept HBA_NONBLOCKING {
        const double th = std::isfinite(thetaRad) ? thetaRad : 0.0;
        const double dMin = std::isfinite(minDistM) ? std::clamp(minDistM, 0.35, 6.0) : 0.35;
        const double dMax = std::isfinite(maxDistM) ? std::clamp(maxDistM, dMin + 0.15, kMaxOrbitMeters) : dMin + 0.15;
        const double w = std::isfinite(stereoWidth01) ? std::clamp(stereoWidth01, 0.0, 1.0) : 0.0;
        const double rx = 0.5 * (dMax - dMin) * (0.25 + 0.75 * w);
        const double ry = 0.5 * (dMax - dMin);
        const double yCenter = 0.5 * (dMin + dMax);

        const double x = rx * std::sin(th);
        const double y = yCenter - ry * std::cos(th);
        const double halfEar = 0.5 * kEarSpacingMeters * (0.25 + 0.75 * w);
        constexpr double zHeight = 0.25;

        const double dxL = x + halfEar;
        const double dxR = x - halfEar;
        distL = std::sqrt(dxL * dxL + y * y + zHeight * zHeight);
        distR = std::sqrt(dxR * dxR + y * y + zHeight * zHeight);

        normX = rx > 1.0e-6 ? std::clamp(x / std::max(rx, ry), -1.0, 1.0) : 0.0;
        normY = ry > 1.0e-6 ? std::clamp((yCenter - y) / std::max(rx, ry), -1.0, 1.0) : 0.0;
    }

    Frame process(double inL, double inR, double thetaRad, double minDistM, double maxDistM, double stereoWidth01,
                  double airDamp01) noexcept HBA_NONBLOCKING {
        const double xL = std::isfinite(inL) ? inL : 0.0;
        const double xR = std::isfinite(inR) ? inR : 0.0;
        delayL_.write(xL);
        delayR_.write(xR);

        const double th = std::isfinite(thetaRad) ? thetaRad : 0.0;
        const double dMin = std::isfinite(minDistM) ? std::clamp(minDistM, 0.35, 6.0) : 0.35;
        const double dMax = std::isfinite(maxDistM) ? std::clamp(maxDistM, dMin + 0.15, kMaxOrbitMeters) : dMin + 0.15;
        const double w = std::isfinite(stereoWidth01) ? std::clamp(stereoWidth01, 0.0, 1.0) : 0.0;
        const double damp = std::isfinite(airDamp01) ? std::clamp(airDamp01, 0.0, 1.0) : 0.0;

        double distL = 1.0;
        double distR = 1.0;
        double normX = 0.0;
        double normY = 0.0;
        orbitGeometry(th, dMin, dMax, w, distL, distR, normX, normY);

        const double delaySamplesL = std::max(1.0, (distL / kSpeedOfSound) * sampleRate_);
        const double delaySamplesR = std::max(1.0, (distR / kSpeedOfSound) * sampleRate_);

        const double rawL = delayL_.read(delaySamplesL);
        const double rawR = delayR_.read(delaySamplesR);

        // Musical compressed distance rolloff (-5 dB max drop) so receding Doppler pitch-bends stay loud & vivid.
        const double attenL = 1.0 / (1.0 + 0.22 * std::log1p(std::max(0.0, distL - dMin) / std::max(dMin, 0.35)));
        const double attenR = 1.0 / (1.0 + 0.22 * std::log1p(std::max(0.0, distR - dMin) / std::max(dMin, 0.35)));

        // Distance-proportional air HF damping.
        const double distFracL = std::clamp((distL - dMin) / std::max(dMax - dMin, 0.25), 0.0, 1.0);
        const double distFracR = std::clamp((distR - dMin) / std::max(dMax - dMin, 0.25), 0.0, 1.0);
        const double fcL = std::clamp(18000.0 * std::exp(-2.8 * damp * distFracL), 850.0, 0.45 * sampleRate_);
        const double fcR = std::clamp(18000.0 * std::exp(-2.8 * damp * distFracR), 850.0, 0.45 * sampleRate_);
        const double gL = 1.0 - std::exp(-kTwoPi * fcL / sampleRate_);
        const double gR = 1.0 - std::exp(-kTwoPi * fcR / sampleRate_);
        airL_ += gL * (rawL - airL_);
        airR_ += gR * (rawR - airR_);

        // Expressive binaural ear-shadow azimuth panning as the source whips across the stereo field.
        const double pan = std::clamp(normX * 0.62 * w, -0.62, 0.62);
        const double gainL = attenL * (1.0 - pan);
        const double gainR = attenR * (1.0 + pan);

        return Frame{airL_ * gainL, airR_ * gainR, normX, normY, 0.5 * (distFracL + distFracR)};
    }

  private:
    double sampleRate_ = 48000.0;
    CubicDelayLine delayL_;
    CubicDelayLine delayR_;
    double airL_ = 0.0;
    double airR_ = 0.0;
};

} // namespace hba::dsp
