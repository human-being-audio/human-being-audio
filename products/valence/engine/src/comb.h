// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence's Comb+ / Comb- filter slot: a 4-point Hermite fractional delay fed back through a damping low-pass
// and a DC blocker. The delay is tuned from the loop's exact phase at the cutoff, so the lowest tooth sits on
// the cutoff (the key's pitch, with key tracking) at every rate; the damping's corner and the DC blocker's
// are in Hz, so the comb sounds the same at every oversampling factor. The delay line is sized in prepare()
// for the lowest cutoff at that rate; nothing allocates on the audio thread.
#pragma once

#include "vl/nonblocking.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace vl::detail {

class VoiceComb {
  public:
    // The lowest tooth reaches down to the lowest cutoff, 20 Hz, at any rate the engine runs.
    static constexpr double kLowestHz = 20.0;
    // The loop's damping low-pass is -3 dB here at every rate: where the comb's damping sat at the default
    // engine rate (48 kHz at 2x) before it was set in Hz.
    static constexpr double kDampHz = 9419.373;
    // The DC blocker inside the loop: keeps Comb+'s tooth at 0 Hz from running away at high resonance, and
    // sits far enough below the lowest tooth that it leaves the teeth's height and pitch alone (its phase is
    // tuned out exactly; what is left of its slope moves a 41 Hz tooth well under a cent).
    static constexpr double kDcHz = 5.0;

    // Sizes the delay for `sampleRate` (allocates: call off the audio thread) and clears it.
    void prepare(double sampleRate) {
        sr_ = std::max(sampleRate, 8000.0);
        // A Comb+ period at the lowest cutoff, what the DC blocker's phase lead adds to it (a twenty-fifth of
        // a period at 20 Hz), and the interpolator's taps.
        const auto need = static_cast<std::size_t>(std::ceil(1.25 * sr_ / kLowestHz)) + 8u;
        std::size_t size = 1u;
        while (size < need)
            size <<= 1u;
        buf_.assign(size, 0.0f);
        mask_ = size - 1u;
        // A one-pole low-pass y += a (x - y) is -3 dB at w when its pole p = 1 - a solves
        // p^2 - (4 - 2 cos w) p + 1 = 0.
        const double w = hba::dsp::kTwoPi * std::min(kDampHz, 0.45 * sr_) / sr_;
        const double b = 2.0 - std::cos(w);
        dampPole_ = b - std::sqrt(b * b - 1.0);
        damp_ = 1.0 - dampPole_;
        dcPole_ = std::exp(-hba::dsp::kTwoPi * kDcHz / sr_);
        tunedHz_ = -1.0;
        clearState();
    }

    // Forgets the history without touching the buffer (which can be megabytes at high rates, and every voice
    // start resets its combs): reads further back than what was written since read as silence.
    void reset() noexcept VL_NONBLOCKING { clearState(); }

    double sampleRate() const noexcept VL_NONBLOCKING { return sr_; }
    std::size_t size() const noexcept VL_NONBLOCKING { return buf_.size(); }

    // The loop delay, in samples, that puts the lowest tooth at `freqHz`: the loop's phase there is a whole
    // turn for Comb+ (teeth at f, 2f, 3f...) and half a turn for Comb-, whose feedback is inverted (teeth at
    // f, 3f, 5f...).
    double loopDelayFor(double freqHz, bool negative) const noexcept VL_NONBLOCKING {
        const double f = std::clamp(freqHz, kLowestHz, 0.35 * sr_);
        const double w = hba::dsp::kTwoPi * f / sr_;
        const double s = std::sin(w), c = std::cos(w);
        const double dampPhase = -std::atan2(dampPole_ * s, 1.0 - dampPole_ * c);
        const double dcPhase = 0.5 * (hba::dsp::kPi - w) - std::atan2(dcPole_ * s, 1.0 - dcPole_ * c);
        const double turn = negative ? hba::dsp::kPi : hba::dsp::kTwoPi;
        return (turn + dampPhase + dcPhase) / w;
    }

    double process(double x, double freqHz, double res01, bool negative) noexcept VL_NONBLOCKING {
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
        const auto at = [this](std::size_t ago) noexcept VL_NONBLOCKING {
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

        lp_ += damp_ * (tap - lp_);
        const double fbSig = lp_ - dcX1_ + dcPole_ * dcY1_;
        dcX1_ = lp_;
        dcY1_ = fbSig;

        const double fb = (negative ? -1.0 : 1.0) * (0.18 + 0.77 * std::clamp(res01, 0.0, 1.0));
        // C^2 softGuard stays strictly linear up to +-1.8 so low bass notes don't choke comb Q or intermodulate!
        const double next = hba::dsp::softGuard(x + fb * fbSig, 1.8, 3.2);
        buf_[write_] = static_cast<float>(next);
        write_ = (write_ + 1u) & mask_;
        written_ = std::min(written_ + 1u, buf_.size());
        return 0.62 * next;
    }

  private:
    void clearState() noexcept VL_NONBLOCKING {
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
    double sr_ = 48000.0;
    double damp_ = 0.45, dampPole_ = 0.55, dcPole_ = 0.997;
    double tunedHz_ = -1.0, delay_ = 2.0;
    bool tunedNegative_ = false;
    double lp_ = 0.0;
    double dcX1_ = 0.0;
    double dcY1_ = 0.0;
};

} // namespace vl::detail
