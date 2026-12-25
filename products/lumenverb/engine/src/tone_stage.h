// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Engine-internal DSP building blocks exposed for exact sine-probe and unit truth tests:
//   - ToneStage: exact bilinear LR4 High-Pass + Butterworth SVF Low-Pass + 1 kHz Tilt EQ
//   - JotShelfState: exact 1st-order bilinear Jot multiband FDN absorption shelf
//   - BoxcarDelayBuffer: drift-free 32-bit modular prefix-sum circular ring for Dark Velvet Noise
//   - CubicDelayLine: Hermite cubic fractional delay line for Doppler-wall FDN & pre-delay
//   - DualHannPitchShifter: click-free quadrature twin-tap Hann pitch shifter for DAFx-26 shimmer
//   - SchroederAllpass: unit-magnitude delay allpass for silky DVN micro-diffusion
#pragma once

#include "ap/space.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/tilt.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ap::internal {

// Wet Tone shaping stage: exact match to ap::wetToneResponse(hz, lowCut, highCut, tilt, sr).
class ToneStage {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sr_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (std::size_t c = 0; c < 2; ++c) {
            lo_[c].reset();
            hi_[c].reset();
            tilt_[c].reset();
        }
        hasCoefs_ = false;
    }

    void update(double lowCutHz, double highCutHz, double tiltDb) noexcept HBA_NONBLOCKING {
        const double lo = std::clamp(lowCutHz, 20.0, 0.45 * sr_);
        const double hi = std::clamp(highCutHz, 200.0, 0.45 * sr_);
        const double ti = std::clamp(tiltDb, -12.0, 12.0);
        if (hasCoefs_ && lo == lastLo_ && hi == lastHi_ && ti == lastTilt_)
            return;
        loC_ = hba::dsp::butterworth(lo, sr_);
        hiC_ = hba::dsp::butterworth(hi, sr_);
        tiltC_ = hba::dsp::TiltCoefs::make(ti, sr_);
        lastLo_ = lo;
        lastHi_ = hi;
        lastTilt_ = ti;
        hasCoefs_ = true;
    }

    double processChannel(std::size_t ch, double x) noexcept HBA_NONBLOCKING {
        const double a = lo_[ch].process(loC_, x);
        const double b = hi_[ch].lowpass(hiC_, a);
        return tilt_[ch].process(tiltC_, b);
    }

  private:
    double sr_ = 48000.0;
    bool hasCoefs_ = false;
    double lastLo_ = 0.0, lastHi_ = 0.0, lastTilt_ = 0.0;
    hba::dsp::SvfCoefs loC_{};
    hba::dsp::SvfCoefs hiC_{};
    hba::dsp::TiltCoefs tiltC_{};
    std::array<hba::dsp::Lr4Highpass, 2> lo_{};
    std::array<hba::dsp::SvfState, 2> hi_{};
    std::array<hba::dsp::TiltState, 2> tilt_{};
};

// Direct-Form II transposed 1st-order Jot absorption shelf: exact match to ap::JotShelfCoefs::magnitudeAt.
struct JotShelfState {
    double s1 = 0.0;

    void reset() noexcept HBA_NONBLOCKING { s1 = 0.0; }

    double process(const JotShelfCoefs& c, double x) noexcept HBA_NONBLOCKING {
        const double y = c.b0 * x + s1;
        s1 = c.b1 * x - c.a1 * y;
        return y;
    }
};

// Zero-drift 32-bit modular fixed-point prefix-sum buffer (50% cache footprint vs uint64, >108 dB dynamic range).
// Exact modular wraparound for boxcar widths W <= 511 samples across input range [-16, +16] (covers 192 kHz full
// Darkness).
class BoxcarDelayBuffer {
  public:
    static constexpr double kScale = static_cast<double>(1U << 18);
    static constexpr double kInvScale = 1.0 / kScale;

    void prepare(std::size_t minSamples) {
        std::size_t sz = 1024;
        while (sz < minSamples + 64)
            sz <<= 1u;
        ring_.assign(sz, 0u);
        mask_ = sz - 1u;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : ring_)
            x = 0u;
        acc_ = 0u;
        write_ = 0u;
    }

    void push(double x) noexcept HBA_NONBLOCKING {
        if (ring_.empty())
            return;
        const double clamped = std::isfinite(x) ? std::clamp(x, -16.0, 16.0) : 0.0;
        const auto q = static_cast<std::int32_t>(std::llround(clamped * kScale));
        acc_ += static_cast<std::uint32_t>(q);
        write_ = (write_ + 1u) & mask_;
        ring_[write_] = acc_;
    }

    // Exact boxcar average of `widthInt` samples ending `delayInt` samples before the latest push.
    double boxcarInt(std::size_t delayInt, std::size_t widthInt) const noexcept HBA_NONBLOCKING {
        const std::uint32_t hi = ring_[(write_ - delayInt) & mask_];
        const std::uint32_t lo = ring_[(write_ - delayInt - widthInt) & mask_];
        const auto diff = static_cast<std::int32_t>(hi - lo);
        return (static_cast<double>(diff) * kInvScale) / static_cast<double>(widthInt);
    }

    // Fast pre-normalized boxcar sum using precomputed `invWidth = kInvScale / widthInt`.
    double boxcarFast(std::size_t delayInt, std::size_t widthInt, double invScaleWidth) const noexcept HBA_NONBLOCKING {
        const std::uint32_t hi = ring_[(write_ - delayInt) & mask_];
        const std::uint32_t lo = ring_[(write_ - delayInt - widthInt) & mask_];
        return static_cast<double>(static_cast<std::int32_t>(hi - lo)) * invScaleWidth;
    }

    // Continuously variable delay and boxcar pulse width (bilinear interpolation in d and W).
    double readBoxcar(double delaySamples, double widthSamples) const noexcept HBA_NONBLOCKING {
        if (ring_.empty())
            return 0.0;
        const double d = std::max(0.0, delaySamples);
        const double w = std::max(1.0, widthSamples);
        const std::size_t w0 = std::max<std::size_t>(1u, std::min(static_cast<std::size_t>(w), mask_ - 2u));
        const std::size_t d0 = std::min(static_cast<std::size_t>(d), mask_ - w0 - 2u);
        const double fd = d - static_cast<double>(d0);
        const double fw = w - static_cast<double>(w0);

        const double v00 = boxcarInt(d0, w0);
        const double v10 = fd > 1.0e-6 ? boxcarInt(d0 + 1u, w0) : v00;
        const double a = v00 + fd * (v10 - v00);
        if (fw <= 1.0e-6)
            return a;
        const double v01 = boxcarInt(d0, w0 + 1u);
        const double v11 = fd > 1.0e-6 ? boxcarInt(d0 + 1u, w0 + 1u) : v01;
        const double b = v01 + fd * (v11 - v01);
        return a + fw * (b - a);
    }

    std::size_t capacity() const noexcept HBA_NONBLOCKING { return ring_.size(); }
    std::size_t mask() const noexcept HBA_NONBLOCKING { return mask_; }

  private:
    std::vector<std::uint32_t> ring_;
    std::size_t mask_ = 0u;
    std::size_t write_ = 0u;
    std::uint32_t acc_ = 0u;
};

// Power-of-two fractional delay line with 4-point Catmull-Rom cubic Hermite interpolation.
class CubicDelayLine {
  public:
    void prepare(std::size_t maxSamples) {
        std::size_t sz = 256;
        while (sz < maxSamples + 16)
            sz <<= 1u;
        buf_.assign(sz, 0.0);
        mask_ = sz - 1u;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : buf_)
            x = 0.0;
        write_ = 0u;
    }

    void push(double x) noexcept HBA_NONBLOCKING {
        if (buf_.empty())
            return;
        buf_[write_] = std::isfinite(x) ? x : 0.0;
        write_ = (write_ + 1u) & mask_;
    }

    // Read after push(x): delaySamples == 0 returns the just-pushed sample; 0..1 blends smoothly
    // down to 0 ms without discontinuity; >= 1 uses 4-point Catmull-Rom cubic Hermite interpolation.
    double read(double delaySamples) const noexcept HBA_NONBLOCKING {
        if (buf_.empty())
            return 0.0;
        const double maxD = static_cast<double>(mask_ - 4u);
        const double d = std::clamp(delaySamples, 0.0, maxD);
        if (d < 1.0) {
            const double y0 = buf_[(write_ - 1u) & mask_];
            const double y1 = buf_[(write_ - 2u) & mask_];
            return y0 + d * (y1 - y0);
        }
        const auto idx = static_cast<std::size_t>(d);
        const double frac = d - static_cast<double>(idx);
        const std::size_t base = write_ - 1u - idx;
        const double y_1 = idx > 0u ? buf_[(base + 1u) & mask_] : buf_[base & mask_];
        const double y0 = buf_[base & mask_];
        const double y1 = buf_[(base - 1u) & mask_];
        const double y2 = buf_[(base - 2u) & mask_];

        const double c0 = y0;
        const double c1 = 0.5 * (y1 - y_1);
        const double c2 = y_1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
        const double c3 = 0.5 * (y2 - y_1) + 1.5 * (y0 - y1);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

    // Read before push(x) for FDN feedback lines: exact integer-sample delay (0-sample offset).
    double readBeforePush(double delaySamples) const noexcept HBA_NONBLOCKING {
        if (buf_.empty())
            return 0.0;
        const double maxD = static_cast<double>(mask_ - 4u);
        const double d = std::clamp(delaySamples, 2.0, maxD);
        const auto idx = static_cast<std::size_t>(d);
        const double frac = d - static_cast<double>(idx);
        const std::size_t base = write_ - idx;
        const double y_1 = buf_[(base + 1u) & mask_];
        const double y0 = buf_[base & mask_];
        const double y1 = buf_[(base - 1u) & mask_];
        const double y2 = buf_[(base - 2u) & mask_];

        const double c0 = y0;
        const double c1 = 0.5 * (y1 - y_1);
        const double c2 = y_1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
        const double c3 = 0.5 * (y2 - y_1) + 1.5 * (y0 - y1);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

  private:
    std::vector<double> buf_;
    std::size_t mask_ = 0u;
    std::size_t write_ = 0u;
};

// Quadrature dual-tap Hann-windowed pitch shifter with configurable prime window & initial phase offset
// for wide, phase-decorrelated stereo shimmer. Single-cosine Hann law guarantees exact w1 + w2 == 1.0.
class DualHannPitchShifter {
  public:
    void prepare(double sampleRate, double windowMs = 64.0, double initialPhase = 0.0) {
        sr_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        initPhase_ = initialPhase - std::floor(initialPhase);
        windowSamples_ = std::max(256.0, std::round(windowMs * 0.001 * sr_));
        delay_.prepare(static_cast<std::size_t>(windowSamples_ * 2.0) + 64u);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        delay_.reset();
        phase_ = initPhase_;
    }

    // Takes `x` in without playing: a shifter that nothing hears yet stays full.
    void hear(double x) noexcept HBA_NONBLOCKING { delay_.push(x); }

    double process(double x, double ratio) noexcept HBA_NONBLOCKING {
        hear(x);
        const double r = std::clamp(ratio, 0.25, 4.0);
        phase_ += (1.0 - r) / windowSamples_;
        phase_ -= std::floor(phase_);
        if (phase_ < 0.0)
            phase_ += 1.0;

        const double p1 = phase_;
        const double p2 = p1 >= 0.5 ? p1 - 0.5 : p1 + 0.5;
        const double w1 = 0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * p1);
        const double w2 = 1.0 - w1;
        const double d1 = 2.0 + p1 * windowSamples_;
        const double d2 = 2.0 + p2 * windowSamples_;
        return w1 * delay_.read(d1) + w2 * delay_.read(d2);
    }

  private:
    double sr_ = 48000.0;
    double windowSamples_ = 3072.0;
    double initPhase_ = 0.0;
    double phase_ = 0.0;
    CubicDelayLine delay_;
};

// Unit-magnitude Schroeder delay allpass for silky micro-diffusion on the Dark Velvet Noise sum.
class SchroederAllpass {
  public:
    void prepare(double delayMs, double sampleRate) {
        const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        delay_ = std::max<std::size_t>(4u, static_cast<std::size_t>(std::llround(delayMs * 0.001 * sr)));
        std::size_t sz = 64u;
        while (sz <= delay_ + 4u)
            sz <<= 1u;
        buf_.assign(sz, 0.0);
        mask_ = sz - 1u;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : buf_)
            x = 0.0;
        write_ = 0u;
    }

    double process(double x, double g) noexcept HBA_NONBLOCKING {
        if (buf_.empty())
            return x;
        const double coef = std::clamp(g, -0.75, 0.75);
        const double delayed = buf_[(write_ - delay_) & mask_];
        const double y = -coef * x + delayed;
        buf_[write_] = x + coef * delayed;
        write_ = (write_ + 1u) & mask_;
        return y;
    }

  private:
    std::vector<double> buf_;
    std::size_t mask_ = 0u;
    std::size_t delay_ = 16u;
    std::size_t write_ = 0u;
};

} // namespace ap::internal
