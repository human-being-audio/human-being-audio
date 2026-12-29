// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tl {

class TapePitch {
  public:
    void prepare(double rate) {
        // Below 16 kHz after decimation, 144 samples fit even beside
        // a 55 Hz lag and the samples arriving during a complete search.
        decimation_ = std::max(1, static_cast<int>(rate / 8000.0));
        rate_ = rate / decimation_;
        silence_ = static_cast<int>(0.021 * rate);
        window_ = std::min(static_cast<int>(std::round(rate_ * 0.012)), 144);
        longest_ = static_cast<int>(std::ceil(rate_ / 55.0)) + 1;
        // Preserve the second and third harmonics of a high note at low rates.
        const double cutoff = rate < 12000.0 ? 2700.0 : 2350.0;
        first_ = hba::dsp::BiquadCoefs::lowpass(cutoff, 0.541196, rate);
        second_ = hba::dsp::BiquadCoefs::lowpass(cutoff, 1.306563, rate);
        for (auto& ch : channels_)
            ch.dc.prepare(25.0, rate_);
        clear();
    }

    void clear() noexcept HBA_NONBLOCKING {
        for (auto& ch : channels_) {
            ch.first.reset();
            ch.second.reset();
            ch.dc.reset();
        }
        write_ = 0;
        skip_ = valid_ = lag_ = 0;
        hz_ = tone_ = raw_ = pass_ = 0.0;
        quiet_ = silence_;
    }

    void push(double left, double right) noexcept HBA_NONBLOCKING {
        if (std::abs(left) + std::abs(right) < 1.0e-9) {
            if (quiet_ >= silence_)
                return;
            if (++quiet_ == silence_) {
                clear();
                return;
            }
        } else {
            quiet_ = 0;
        }
        raw_ += left * left + right * right;
        const auto filter = [&](Channel& ch, double x) noexcept HBA_NONBLOCKING {
            return ch.second.process(second_, ch.first.process(first_, x));
        };
        const double a = filter(channels_[0], left);
        const double b = filter(channels_[1], right);
        if (++skip_ < decimation_)
            return;
        skip_ = 0;
        pass_ += a * a + b * b;
        tape_[write_] = {channels_[0].dc.process(a), channels_[1].dc.process(b)};
        write_ = (write_ + 1) & mask;
        if (valid_ < window_ + longest_)
            ++valid_;
        if (valid_ < window_)
            return;
        if (lag_ == 0) {
            anchor_ = write_ - static_cast<std::size_t>(window_);
            // If almost all the power was above the analysis band, a residue of
            // decimation could turn a high whistle into a confident bass note.
            extent_ = pass_ * decimation_ > 0.015 * raw_ ? valid_ - window_ : 0;
            raw_ = pass_ = 0.0;
            peak_ = period_ = 0.0;
            previous_ = current_ = 1.0;
            separated_ = false;
        }
        // Hold the same pair of windows throughout a search. Pay for four
        // lags per analysis sample so a short host block never gets a full scan.
        for (int i = 0; i < 4 && lag_ < longest_; ++i) {
            ++lag_;
            const double next = lag_ <= extent_ ? correlation(lag_) : 0.0;
            // Adjacent samples near opposite phases are close to the
            // decimated Nyquist frequency. Their best match can skip cycles.
            if (lag_ == 1 && next < -0.72)
                extent_ = 0;
            // Ignore ripples near zero lag on a noisy bass note.
            if (next < 0.25)
                separated_ = true;
            if (lag_ <= extent_ && separated_ && current_ > previous_ && current_ >= next && current_ > 0.30) {
                // Fit a cosine to the three neighbours. Recovering the
                // peak between samples matters at the shortest periods.
                const double cosine = std::clamp((previous_ + next) / (2.0 * current_), -0.95, 0.99999999);
                const double offset = 0.5 * (next - previous_) / std::sqrt(1.0 - cosine * cosine);
                const double value = std::sqrt(current_ * current_ + offset * offset);
                // Repeat peaks at two or three times a period often line up
                // better on the sample grid. Require a meaningful improvement.
                if (value > peak_ + (period_ < rate_ / 1100.0 ? 0.018 : 0.04)) {
                    peak_ = value;
                    period_ = static_cast<double>(lag_ - 1);
                    cosine_ = cosine;
                    tangent_ = offset / current_;
                }
            }
            previous_ = current_;
            current_ = next;
        }
        if (lag_ == longest_) {
            lag_ = 0;
            if (period_ > 0.0)
                period_ += std::atan(tangent_) / std::acos(cosine_);
            tone_ = std::clamp((peak_ - 0.44) / 0.52, 0.0, 1.0);
            hz_ = peak_ >= 0.85 && period_ >= rate_ / 1100.0 ? rate_ / period_ : 0.0;
        }
    }

    double hz() const noexcept HBA_NONBLOCKING { return hz_; }
    double tone() const noexcept HBA_NONBLOCKING { return tone_; }

  private:
    struct Channel {
        hba::dsp::BiquadState first, second;
        hba::dsp::DcBlocker dc;
    };
    struct Sample {
        double l, r;
    };
    static constexpr std::size_t mask = 511;
    std::array<Sample, mask + 1> tape_{};
    hba::dsp::BiquadCoefs first_, second_;
    std::array<Channel, 2> channels_{};
    std::size_t write_ = 0, anchor_ = 0;
    bool separated_ = false;
    int silence_ = 0, quiet_ = 0;
    double pass_ = 0.0, raw_ = 0.0;
    int decimation_ = 1, window_ = 0, longest_ = 0;
    int valid_ = 0, extent_ = 0, skip_ = 0, lag_ = 0;
    double rate_ = 0.0, previous_ = 0.0, current_ = 0.0;
    double cosine_ = 0.0, tangent_ = 0.0, period_ = 0.0, peak_ = 0.0;
    double hz_ = 0.0, tone_ = 0.0;

    // Dot products keep an inverted pair as periodic as a centre note.
    double correlation(int lag) const noexcept HBA_NONBLOCKING {
        double dot = 0, energy = 0;
        for (int k = 0; k < window_; ++k) {
            const std::size_t j = anchor_ + static_cast<std::size_t>(k);
            const Sample a = tape_[j & mask];
            const Sample b = tape_[(j - static_cast<std::size_t>(lag)) & mask];
            dot += a.l * b.l + a.r * b.r;
            energy += a.l * a.l + a.r * a.r + b.l * b.l + b.r * b.r;
        }
        return 2.0 * dot / (energy + window_ * 1.0e-8);
    }
};
} // namespace tl
