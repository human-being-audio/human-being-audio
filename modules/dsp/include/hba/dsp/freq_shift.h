// SPDX-License-Identifier: GPL-3.0-or-later
// Single-sideband Hilbert Bode Frequency Shifter using Laurent de Soras's
// elliptic two-path allpass design (NIST DLMF 22.2.E1 AGM elliptic nome,
// 8 2nd-order allpass sections per quadrature path). The half-band it is
// designed from has hiir's transition bandwidth of 40/fs (40 Hz at any rate);
// as a Hilbert pair that band straddles DC and Nyquist, so the 90-degree
// difference holds from 20 Hz to fs/2 - 20 Hz across 8..384 kHz. There the
// image sits at the design's equiripple floor (measured: -90 dB at 48 kHz,
// -69 dB at 384 kHz, as the fixed 40 Hz grows narrower against fs); below
// 20 Hz it climbs (-32 dB at 10 Hz, 48 kHz). Zero heap allocation and
// strictly [[clang::nonblocking]].
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp {

struct HilbertCoefs {
    static constexpr std::size_t kSectionCount = 16; // 8 real + 8 imag 2nd-order allpasses
    std::array<double, kSectionCount> a{};
    double sampleRate = 48000.0;

    static double agm(double x, double y) noexcept HBA_NONBLOCKING {
        for (int iter = 0; iter < 16; ++iter) {
            const double next = std::sqrt(x * y);
            x = 0.5 * (x + y);
            y = next;
        }
        return x;
    }

    static HilbertCoefs make(double sampleRateHz) noexcept HBA_NONBLOCKING {
        HilbertCoefs out{};
        // Keep the true rate so the quadrature oscillator shifts at the exact Hz at 8x/16x oversampling,
        // while clamping the elliptic transition bandwidth at the 384 kHz design floor for numerical stability.
        const double sr = std::isfinite(sampleRateHz) ? std::max(sampleRateHz, 8000.0) : 48000.0;
        out.sampleRate = sr;
        const double designRate = std::clamp(sr, 8000.0, 384000.0);
        // hiir's PolyphaseIir2Designer: k = tan^2((1 - 2 * tbw) * pi / 4), here with tbw = 40 / designRate.
        const double k = std::pow(std::tan((1.0 - 80.0 / designRate) * kPi * 0.25), 2.0);
        const double q = std::exp(-kPi * agm(1.0, std::sqrt(std::max(1.0e-18, 1.0 - k * k))) / agm(1.0, k));
        constexpr int order = static_cast<int>(2u * kSectionCount + 1u);
        for (std::size_t i = 0; i < kSectionCount; ++i) {
            const double c = static_cast<double>(i + 1u);
            double num = 0.0;
            double den = 0.5;
            for (int term = 0; term < 32; ++term) {
                const double sign = (term & 1) == 0 ? 1.0 : -1.0;
                const double t = static_cast<double>(term);
                num += sign * std::pow(q, t * (t + 1.0)) * std::sin((2.0 * t + 1.0) * c * kPi / order);
                if (term > 0)
                    den += sign * std::pow(q, t * t) * std::cos(2.0 * t * c * kPi / order);
            }
            const double ratio = num * std::pow(q, 0.25) / den;
            const double sq = ratio * ratio;
            const double x = std::sqrt(std::max(0.0, (1.0 - sq * k) * (1.0 - sq / k))) / (1.0 + sq);
            out.a[i] = std::clamp((1.0 - x) / (1.0 + x), 1.0e-9, 1.0 - 1.0e-9);
        }
        return out;
    }
};

struct HilbertQuadrature {
    struct Section {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

        double process(double input, double coef) noexcept HBA_NONBLOCKING {
            const double v = coef * (input + y2) - x2;
            const double y = std::abs(v) < 1.0e-30 ? 0.0 : v;
            x2 = x1;
            x1 = input;
            y2 = y1;
            y1 = y;
            return y;
        }
    };

    std::array<Section, HilbertCoefs::kSectionCount> sections{};
    double delayed = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        sections = {};
        delayed = 0.0;
    }

    std::array<double, 2> process(double input, const HilbertCoefs& coefs) noexcept HBA_NONBLOCKING {
        double re = input;
        double im = input;
        for (std::size_t i = 0; i < HilbertCoefs::kSectionCount; ++i) {
            if ((i & 1u) == 0u)
                re = sections[i].process(re, coefs.a[i]);
            else
                im = sections[i].process(im, coefs.a[i]);
        }
        const double prevIm = delayed;
        delayed = im;
        return {re, prevIm};
    }
};

// Lightweight per-voice mono Bode Frequency Shifter sharing precomputed HilbertCoefs.
class FreqShifterVoice {
  public:
    void reset() noexcept HBA_NONBLOCKING {
        quad_.reset();
        phase_ = 0.0;
        fb_ = 0.0;
        dcPrevX_ = 0.0;
        dcPrevY_ = 0.0;
    }

    // One sample. shiftHz is clamped to [-4000, +4000], feedback01 to [0, 0.82], mix (dry 0 .. wet 1) to [0, 1].
    double process(double x, double shiftHz, double feedback01, const HilbertCoefs& coefs,
                   double mix = 1.0) noexcept HBA_NONBLOCKING {
        const double fbAmt = std::clamp(feedback01, 0.0, 0.82);
        const double in = softS1Limit(x + fbAmt * fb_, 2.0);
        const auto [re, im] = quad_.process(in, coefs);

        const double hz = std::clamp(shiftHz, -4000.0, 4000.0);
        const double shifted = re * std::cos(phase_) - im * std::sin(phase_);
        phase_ += kTwoPi * hz / coefs.sampleRate;
        if (phase_ >= kPi)
            phase_ -= kTwoPi * std::floor((phase_ + kPi) / kTwoPi);
        else if (phase_ < -kPi)
            phase_ += kTwoPi * std::floor((-phase_ + kPi) / kTwoPi);

        // Gentle ~28 Hz DC guard inside feedback loop prevents sub-Hz build-up on negative shifts
        const double dcAlpha = 1.0 - std::clamp(176.0 / coefs.sampleRate, 1.0e-4, 0.05);
        const double fbClean = shifted - dcPrevX_ + dcAlpha * dcPrevY_;
        dcPrevX_ = shifted;
        dcPrevY_ = std::abs(fbClean) < 1.0e-30 ? 0.0 : fbClean;
        fb_ = softS1Limit(dcPrevY_, 1.6);

        const double m = std::clamp(mix, 0.0, 1.0);
        return x + m * (shifted - x);
    }

  private:
    HilbertQuadrature quad_{};
    double phase_ = 0.0;
    double fb_ = 0.0;
    double dcPrevX_ = 0.0;
    double dcPrevY_ = 0.0;
};

// Self-contained stereo Bode Frequency Shifter: left shifts by shiftHz - spreadHz / 2, right by
// shiftHz + spreadHz / 2. prepare() computes the Hilbert coefficients for the sample rate (8..384 kHz).
class StereoFreqShifter {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        coefs_ = HilbertCoefs::make(sampleRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        left_.reset();
        right_.reset();
    }

    void process(double& l, double& r, double shiftHz, double spreadHz, double feedback01,
                 double mix = 1.0) noexcept HBA_NONBLOCKING {
        l = left_.process(l, shiftHz - 0.5 * spreadHz, feedback01, coefs_, mix);
        r = right_.process(r, shiftHz + 0.5 * spreadHz, feedback01, coefs_, mix);
    }

  private:
    HilbertCoefs coefs_{};
    FreqShifterVoice left_{};
    FreqShifterVoice right_{};
};

} // namespace hba::dsp
