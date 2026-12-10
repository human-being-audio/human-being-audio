// SPDX-License-Identifier: AGPL-3.0-or-later
// Silky BBD-style quadrature Stereo Dimension applied strictly above the mono bass crossover.
// Keeps low-end phase 100% locked while giving rolling basses, Reeses and synthwave pads lush width.
#pragma once

#include "tf/nonblocking.h"

#include <hba/dsp/control.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tf::dsp {

class StereoDimension {
  public:
    static constexpr int kBufSize = 8192; // > 40 ms at 192 kHz base rate
    static_assert((kBufSize & (kBufSize - 1)) == 0, "kBufSize must be a power of two");

    void prepare(double sampleRate) noexcept TF_NONBLOCKING {
        fs_ = std::max(sampleRate, 8000.0);
        // Warm 4.8 kHz BBD tone darkening on the wet chorus taps only.
        toneCoef_ = 1.0 - std::exp(-hba::dsp::kTwoPi * std::min(4800.0, 0.42 * fs_) / fs_);
        reset();
    }

    void reset() noexcept TF_NONBLOCKING {
        for (auto& x : bufL_)
            x = 0.0f;
        for (auto& x : bufR_)
            x = 0.0f;
        lpL_ = lpR_ = 0.0;
        wp_ = 0;
        phase_ = 0.0;
    }

    // Processes the high-passed stereo band (strictly above xover) in place.
    void process(double& l, double& r, double amount, double rateHz) noexcept TF_NONBLOCKING {
        if (amount <= 1.0e-5) {
            // Keep delay line primed quietly so engaging chorus produces zero stale burst.
            const auto wi = static_cast<std::size_t>(wp_);
            bufL_[wi] = static_cast<float>(l);
            bufR_[wi] = static_cast<float>(r);
            wp_ = (wp_ + 1) & (kBufSize - 1);
            lpL_ = lpR_ = 0.0;
            return;
        }
        const auto wi = static_cast<std::size_t>(wp_);
        bufL_[wi] = static_cast<float>(l);
        bufR_[wi] = static_cast<float>(r);

        phase_ += std::clamp(rateHz, 0.05, 6.0) / fs_;
        if (phase_ >= 1.0)
            phase_ -= 1.0;

        // Smooth dual-tap quadrature modulation: opposing L/R phase gives lush spaciousness without pitch wobble.
        const double s1 = std::sin(hba::dsp::kTwoPi * phase_);
        const double c1 = std::cos(hba::dsp::kTwoPi * phase_);
        const double baseMs = 7.5;
        const double depthMs = 2.6 + 1.8 * amount;
        const double dL1 = std::clamp((baseMs + depthMs * s1) * 1.0e-3 * fs_, 2.0, static_cast<double>(kBufSize - 4));
        const double dL2 =
            std::clamp((baseMs * 1.38 - depthMs * 0.72 * c1) * 1.0e-3 * fs_, 2.0, static_cast<double>(kBufSize - 4));
        const double dR1 = std::clamp((baseMs - depthMs * s1) * 1.0e-3 * fs_, 2.0, static_cast<double>(kBufSize - 4));
        const double dR2 =
            std::clamp((baseMs * 1.38 + depthMs * 0.72 * c1) * 1.0e-3 * fs_, 2.0, static_cast<double>(kBufSize - 4));

        const auto readTap = [&](const std::array<float, kBufSize>& buf, double delay) noexcept TF_NONBLOCKING {
            const int di = static_cast<int>(delay);
            const double frac = delay - static_cast<double>(di);
            constexpr int kMask = kBufSize - 1;
            const double y0 = buf[static_cast<std::size_t>((wp_ - di) & kMask)];
            const double y1 = buf[static_cast<std::size_t>((wp_ - di - 1) & kMask)];
            return y0 + frac * (y1 - y0);
        };

        // Cross-fed dual taps create natural Dimension-style stereo depth.
        const double wetRawL = 0.62 * readTap(bufL_, dL1) + 0.38 * readTap(bufR_, dL2);
        const double wetRawR = 0.62 * readTap(bufR_, dR1) + 0.38 * readTap(bufL_, dR2);
        lpL_ += toneCoef_ * (wetRawL - lpL_);
        lpR_ += toneCoef_ * (wetRawR - lpR_);

        wp_ = (wp_ + 1) & (kBufSize - 1);

        // Equal-power wet/dry blend: preserves full body while expanding stereo shimmer.
        const double mix = 0.52 * std::clamp(amount, 0.0, 1.0);
        const double dryGain = std::sqrt(1.0 - mix * mix * 0.65);
        l = dryGain * l + mix * lpL_;
        r = dryGain * r + mix * lpR_;
    }

  private:
    double fs_ = 48000.0;
    double toneCoef_ = 0.5;
    std::array<float, kBufSize> bufL_{};
    std::array<float, kBufSize> bufR_{};
    double lpL_ = 0.0, lpR_ = 0.0;
    int wp_ = 0;
    double phase_ = 0.0;
};

} // namespace tf::dsp
