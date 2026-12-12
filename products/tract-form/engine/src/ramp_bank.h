// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "tf/nonblocking.h"

#include <array>
#include <cstddef>

namespace tf::dsp {

// N values, each moving exactly as an hba::dsp::Ramp would, for banks that are only ever retargeted all
// together over the same number of steps. One counter for the bank lets a step vectorise.
template <std::size_t N> class RampBank {
  public:
    std::array<double, N> value{};

    void to(const std::array<double, N>& end, int steps) noexcept TF_NONBLOCKING {
        if (steps <= 0) {
            snap(end);
            return;
        }
        for (std::size_t i = 0; i < N; ++i) {
            target_[i] = end[i];
            increment_[i] = (end[i] - value[i]) / steps;
        }
        remaining_ = steps;
    }

    void snap(const std::array<double, N>& v) noexcept TF_NONBLOCKING {
        value = v;
        target_ = v;
        for (auto& x : increment_)
            x = 0.0;
        remaining_ = 0;
    }

    // One value settles at `v` while the rest finish their steps. x + -0.0 is x for every x, -0.0 included.
    void snap(std::size_t i, double v) noexcept TF_NONBLOCKING {
        value[i] = v;
        target_[i] = v;
        increment_[i] = -0.0;
    }

    void next() noexcept TF_NONBLOCKING {
        if (remaining_ <= 0)
            return;
        if (--remaining_ == 0) {
            value = target_;
            return;
        }
        for (std::size_t i = 0; i < N; ++i)
            value[i] += increment_[i];
    }

  private:
    std::array<double, N> increment_{};
    std::array<double, N> target_{};
    int remaining_ = 0;
};

} // namespace tf::dsp
