// SPDX-License-Identifier: GPL-3.0-or-later
// A feedback comb as a filter (Comb+ / Comb-): a 4-point Hermite fractional delay fed back through a damping
// low-pass and a DC blocker. The delay is tuned from the loop's exact phase at the cutoff, so the lowest tooth
// sits on the cutoff (the key's pitch, with key tracking) at every rate; the damping's corner and the DC
// blocker's are in Hz, so the comb sounds the same at every oversampling factor. The delay line is sized in
// prepare() for the lowest cutoff at that rate; nothing allocates on the audio thread.
//
// The loop is linear below the guard's knee (+-1.8), where it plays exactly
//   H(z) = 0.62 / (1 - fb L(z)),  L(z) = Hermite(z) Damp(z) Dc(z)
// which combLoop() returns, so a picture of the teeth is the comb (hba/dsp/filter_response.h).
#pragma once

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace hba::dsp {

// What the loop's two one-poles are at a sample rate.
struct CombTuning {
    double sampleRate = 48000.0;
    double damp = 0.45;     // the damping low-pass: y += damp (x - y)
    double dampPole = 0.55; // 1 - damp
    double dcPole = 0.997;  // the DC blocker's pole

    // The lowest tooth reaches down to the lowest cutoff, 20 Hz, at any rate.
    static constexpr double kLowestHz = 20.0;
    // The loop's damping low-pass is -3 dB here at every rate.
    static constexpr double kDampHz = 9419.373;
    // The DC blocker inside the loop: keeps Comb+'s tooth at 0 Hz from running away at high resonance, and
    // sits far enough below the lowest tooth that it leaves the teeth's height and pitch alone (its phase is
    // tuned out exactly; what is left of its slope moves a 41 Hz tooth well under a cent).
    static constexpr double kDcHz = 5.0;
    // The loop's output, and the feedback at resonance 0 and what resonance adds to it.
    static constexpr double kOutputGain = 0.62;
    static constexpr double kFeedbackFloor = 0.18;
    static constexpr double kFeedbackSpan = 0.77;

    static CombTuning make(double sampleRateHz) noexcept HBA_NONBLOCKING {
        CombTuning t;
        t.sampleRate = std::isfinite(sampleRateHz) ? std::max(sampleRateHz, 8000.0) : 48000.0;
        // A one-pole low-pass y += a (x - y) is -3 dB at w when its pole p = 1 - a solves
        // p^2 - (4 - 2 cos w) p + 1 = 0.
        const double w = kTwoPi * std::min(kDampHz, 0.45 * t.sampleRate) / t.sampleRate;
        const double b = 2.0 - std::cos(w);
        t.dampPole = b - std::sqrt(b * b - 1.0);
        t.damp = 1.0 - t.dampPole;
        t.dcPole = std::exp(-kTwoPi * kDcHz / t.sampleRate);
        return t;
    }

    // The loop delay, in samples, that puts the lowest tooth at `freqHz`: the loop's phase there is a whole
    // turn for Comb+ (teeth at f, 2f, 3f...) and half a turn for Comb-, whose feedback is inverted (teeth at
    // f, 3f, 5f...).
    double loopDelayFor(double freqHz, bool negative) const noexcept HBA_NONBLOCKING {
        const double f = std::clamp(freqHz, kLowestHz, 0.35 * sampleRate);
        const double w = kTwoPi * f / sampleRate;
        const double s = std::sin(w), c = std::cos(w);
        const double dampPhase = -std::atan2(dampPole * s, 1.0 - dampPole * c);
        const double dcPhase = 0.5 * (kPi - w) - std::atan2(dcPole * s, 1.0 - dcPole * c);
        const double turn = negative ? kPi : kTwoPi;
        return (turn + dampPhase + dcPhase) / w;
    }

    // The samples a delay line needs at this rate: a Comb+ period at the lowest cutoff, what the DC blocker's
    // phase lead adds to it (a twenty-fifth of a period at 20 Hz), and the interpolator's taps, as a power of 2.
    std::size_t bufferSize() const noexcept HBA_NONBLOCKING {
        const auto need = static_cast<std::size_t>(std::ceil(1.25 * sampleRate / kLowestHz)) + 8u;
        std::size_t size = 1u;
        while (size < need)
            size <<= 1u;
        return size;
    }

    // The delay as played for a cutoff: loopDelayFor, held inside the line.
    double delayFor(double freqHz, bool negative) const noexcept HBA_NONBLOCKING {
        return std::clamp(loopDelayFor(freqHz, negative), 2.0, static_cast<double>(bufferSize() - 5u));
    }

    static double feedback(double res01, bool negative) noexcept HBA_NONBLOCKING {
        return (negative ? -1.0 : 1.0) * (kFeedbackFloor + kFeedbackSpan * std::clamp(res01, 0.0, 1.0));
    }

    // The slowest time constant the loop decays with, in seconds. The teeth lose the feedback once a trip. What the
    // DC blocker holds of an offset is slower at a high Tune: inverted feedback moves its pole from 1 - e to
    // 1 - e / (1 + |feedback|).
    double ringTau(double freqHz, double res01, bool negative) const noexcept HBA_NONBLOCKING {
        const double fed = feedback(res01, negative);
        const double teeth = delayFor(freqHz, negative) / sampleRate / -std::log(std::abs(fed));
        return std::max(teeth, (1.0 - fed) / (kTwoPi * kDcHz));
    }
};

// The four taps' weights of the Hermite (Catmull-Rom) interpolator at fraction t: the samples d0 - 1, d0,
// d0 + 1 and d0 + 2 back.
constexpr std::array<double, 4> hermiteWeights(double t) noexcept {
    const double t2 = t * t, t3 = t2 * t;
    return {-0.5 * t + t2 - 0.5 * t3, 1.0 - 2.5 * t2 + 1.5 * t3, 0.5 * t + 2.0 * t2 - 1.5 * t3, -0.5 * t2 + 0.5 * t3};
}

// The comb's loop L at `hz`: the interpolated delay, the damping low-pass and the DC blocker, once round.
inline std::complex<double> combLoop(const CombTuning& tuning, double hz, double freqHz, bool negative) noexcept {
    const double w = kTwoPi * hz / tuning.sampleRate;
    const std::complex<double> z1 = std::polar(1.0, -w); // z^-1
    const double delay = tuning.delayFor(freqHz, negative);
    const double d0 = std::floor(delay);
    const auto weights = hermiteWeights(delay - d0);
    std::complex<double> tap{};
    for (int i = 0; i < 4; ++i)
        tap += weights[static_cast<std::size_t>(i)] * std::polar(1.0, -w * (d0 - 1.0 + static_cast<double>(i)));
    const std::complex<double> damp = tuning.damp / (1.0 - tuning.dampPole * z1);
    const std::complex<double> dc = (1.0 - z1) / (1.0 - tuning.dcPole * z1);
    return tap * damp * dc;
}

class FeedbackComb {
  public:
    static constexpr double kLowestHz = CombTuning::kLowestHz;

    // Sizes the delay for `sampleRate` (allocates: call off the audio thread) and clears it.
    void prepare(double sampleRate) {
        tuning_ = CombTuning::make(sampleRate);
        const std::size_t size = tuning_.bufferSize();
        buf_.assign(size, 0.0f);
        mask_ = size - 1u;
        tunedHz_ = -1.0;
        clearState();
    }

    // Forgets the history without touching the buffer (which can be megabytes at high rates, and every voice
    // start resets its combs): reads further back than what was written since read as silence.
    void reset() noexcept HBA_NONBLOCKING { clearState(); }

    double sampleRate() const noexcept HBA_NONBLOCKING { return tuning_.sampleRate; }
    std::size_t size() const noexcept HBA_NONBLOCKING { return buf_.size(); }
    const CombTuning& tuning() const noexcept HBA_NONBLOCKING { return tuning_; }
    double loopDelayFor(double freqHz, bool negative) const noexcept HBA_NONBLOCKING {
        return tuning_.loopDelayFor(freqHz, negative);
    }

    double process(double x, double freqHz, double res01, bool negative) noexcept HBA_NONBLOCKING {
        if (buf_.empty())
            return x;
        if (freqHz != tunedHz_ || negative != tunedNegative_) {
            tunedHz_ = freqHz;
            tunedNegative_ = negative;
            delay_ = std::clamp(loopDelayFor(freqHz, negative), 2.0, static_cast<double>(buf_.size() - 5u));
        }
        const auto d0 = static_cast<std::size_t>(delay_);
        const double t = delay_ - static_cast<double>(d0);
        // The sample written `ago` samples back (1 is the last), or silence if it was not written since reset.
        const auto at = [this](std::size_t ago) noexcept HBA_NONBLOCKING {
            return ago <= written_ ? static_cast<double>(buf_[(write_ - ago) & mask_]) : 0.0;
        };
        // 4-point Cubic Hermite tap preserves upper-harmonic crispness even on fractional bass/lead combs
        const double ym1 = at(d0 - 1u);
        const double y0 = at(d0);
        const double y1 = at(d0 + 1u);
        const double y2 = at(d0 + 2u);
        const double c0 = y0;
        const double c1 = 0.5 * (y1 - ym1);
        const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
        const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
        const double tap = ((c3 * t + c2) * t + c1) * t + c0;

        lp_ += tuning_.damp * (tap - lp_);
        const double fbSig = lp_ - dcX1_ + tuning_.dcPole * dcY1_;
        dcX1_ = lp_;
        dcY1_ = fbSig;

        const double fb = CombTuning::feedback(res01, negative);
        // C^2 softGuard stays strictly linear up to +-1.8 so low bass notes don't choke comb Q or intermodulate!
        const double next = softGuard(x + fb * fbSig, 1.8, 3.2);
        buf_[write_] = static_cast<float>(next);
        write_ = (write_ + 1u) & mask_;
        written_ = std::min(written_ + 1u, buf_.size());
        return CombTuning::kOutputGain * next;
    }

  private:
    void clearState() noexcept HBA_NONBLOCKING {
        write_ = 0;
        written_ = 0;
        lp_ = 0.0;
        dcX1_ = 0.0;
        dcY1_ = 0.0;
    }

    std::vector<float> buf_{};
    std::size_t mask_ = 0;
    std::size_t write_ = 0;
    std::size_t written_ = 0; // samples written since the last reset, at most the buffer's size
    CombTuning tuning_{};
    double tunedHz_ = -1.0, delay_ = 2.0;
    bool tunedNegative_ = false;
    double lp_ = 0.0;
    double dcX1_ = 0.0;
    double dcY1_ = 0.0;
};

} // namespace hba::dsp
