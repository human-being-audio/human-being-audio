// SPDX-License-Identifier: AGPL-3.0-or-later
// Engine-internal DSP building blocks for Remanence:
//   - TapeToneStage: exact Head-Bump peaking biquad + Gap-Loss 12 dB SVF LP + 1 kHz bilinear Tilt
//     matching rm::tapeToneMagnitude() within 0.05 dB.
//   - HermiteDelayRing: power-of-two fractional cubic Hermite delay line for click-free Doppler glide.
//   - QuadratureLfo: trig-free quadrature oscillator for zero-CPU wow, flutter, and scrape-flutter.
#pragma once

#include "rm/nonblocking.h"
#include "rm/tape.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rm::detail {

class TapeToneStage {
  public:
    void prepare(double sampleRate) noexcept RM_NONBLOCKING {
        sr_ = std::max(sampleRate, 8000.0);
        reset();
        setParams(TapeSpeed::ips15, 0.32, 0.24, 0.15, 0.0);
    }

    void reset() noexcept RM_NONBLOCKING {
        bumpL_.reset();
        bumpR_.reset();
        gapL_.reset();
        gapR_.reset();
        tiltL_.reset();
        tiltR_.reset();
    }

    void setParams(TapeSpeed speed, double headBump01, double gapLoss01, double wear01,
                   double tiltDb) noexcept RM_NONBLOCKING {
        const double bumpDb = headBumpGainDb(headBump01);
        bumpActive_ = bumpDb > 1.0e-4;
        if (bumpActive_)
            bumpCoefs_ = hba::dsp::BiquadCoefs::peak(headBumpHz(speed), 1.35, bumpDb, sr_);
        const double gapHz = effectiveGapCutoffHz(speed, gapLoss01, wear01);
        gapCoefs_ = hba::dsp::SvfCoefs::make(gapHz, 0.7071067811865475, sr_);
        tiltCoefs_ = hba::dsp::response::TiltCoefs::make(std::clamp(tiltDb, -12.0, 12.0), sr_);
        tiltActive_ = std::abs(tiltDb) > 1.0e-4;
    }

    void copyCoefsFrom(const TapeToneStage& other) noexcept RM_NONBLOCKING {
        bumpActive_ = other.bumpActive_;
        tiltActive_ = other.tiltActive_;
        bumpCoefs_ = other.bumpCoefs_;
        gapCoefs_ = other.gapCoefs_;
        tiltCoefs_ = other.tiltCoefs_;
    }

    void process(double& l, double& r) noexcept RM_NONBLOCKING {
        if (bumpActive_) {
            l = bumpL_.process(bumpCoefs_, l);
            r = bumpR_.process(bumpCoefs_, r);
        }
        l = gapL_.lowpass(gapCoefs_, l);
        r = gapR_.lowpass(gapCoefs_, r);
        if (tiltActive_) {
            l = tiltL_.process(tiltCoefs_, l);
            r = tiltR_.process(tiltCoefs_, r);
        }
    }

  private:
    double sr_ = 48000.0;
    bool bumpActive_ = false;
    bool tiltActive_ = false;
    hba::dsp::BiquadCoefs bumpCoefs_{};
    hba::dsp::BiquadState bumpL_{}, bumpR_{};
    hba::dsp::SvfCoefs gapCoefs_{};
    hba::dsp::SvfState gapL_{}, gapR_{};
    hba::dsp::response::TiltCoefs tiltCoefs_{};
    hba::dsp::response::TiltState tiltL_{}, tiltR_{};
};

// Power-of-two circular delay buffer with 4-point Catmull-Rom cubic Hermite interpolation.
class HermiteDelayRing {
  public:
    void prepare(std::size_t maxSamples) {
        std::size_t cap = 64;
        while (cap < maxSamples + 16)
            cap <<= 1u;
        buf_.assign(cap, 0.0);
        mask_ = cap - 1u;
        write_ = 0;
    }

    void reset() noexcept RM_NONBLOCKING {
        for (double& s : buf_)
            s = 0.0;
        write_ = 0;
    }

    void push(double x) noexcept RM_NONBLOCKING {
        buf_[write_] = x;
        write_ = (write_ + 1u) & mask_;
    }

    double read(double delaySamples) const noexcept RM_NONBLOCKING {
        const double maxD = static_cast<double>(mask_ - 4u);
        const double d = std::clamp(delaySamples, 2.0, maxD);
        const auto i = static_cast<std::size_t>(d);
        const double f = d - static_cast<double>(i);
        const std::size_t idx0 = (write_ - i) & mask_;
        const double y0 = buf_[(idx0 + 1u) & mask_];
        const double y1 = buf_[idx0];
        const double y2 = buf_[(idx0 - 1u) & mask_];
        const double y3 = buf_[(idx0 - 2u) & mask_];
        const double c0 = y1;
        const double c1 = 0.5 * (y2 - y0);
        const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
        const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + c0;
    }

  private:
    std::vector<double> buf_;
    std::size_t mask_ = 0;
    std::size_t write_ = 0;
};

// Trig-free quadrature oscillator (renormalized periodically to prevent drift).
class QuadratureLfo {
  public:
    void reset(double phaseRad = 0.0) noexcept RM_NONBLOCKING {
        c_ = std::cos(phaseRad);
        s_ = std::sin(phaseRad);
        stepCount_ = 0;
    }

    void setRate(double hz, double sampleRate) noexcept RM_NONBLOCKING {
        const double w = hba::dsp::kTwoPi * std::clamp(hz, 0.01, 40.0) / std::max(sampleRate, 8000.0);
        dc_ = std::cos(w);
        ds_ = std::sin(w);
    }

    double next() noexcept RM_NONBLOCKING {
        const double nc = c_ * dc_ - s_ * ds_;
        const double ns = s_ * dc_ + c_ * ds_;
        c_ = nc;
        s_ = ns;
        if ((++stepCount_ & 63u) == 0u) {
            const double inv = 1.5 - 0.5 * (c_ * c_ + s_ * s_);
            c_ *= inv;
            s_ *= inv;
        }
        return s_;
    }

  private:
    double c_ = 1.0, s_ = 0.0;
    double dc_ = 1.0, ds_ = 0.0;
    std::uint32_t stepCount_ = 0;
};

} // namespace rm::detail
