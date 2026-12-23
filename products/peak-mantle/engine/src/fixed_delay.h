// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace cr::detail {

// Fixed-capacity non-allocating integer delay line.
template <int MaxD> class FixedDelay {
  public:
    void setDelay(int delay) noexcept HBA_NONBLOCKING {
        delay_ = std::clamp(delay, 0, MaxD);
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : buf_)
            x = 0.0;
        pos_ = 0;
    }
    double process(double x) noexcept HBA_NONBLOCKING {
        if (delay_ == 0)
            return x;
        buf_[static_cast<std::size_t>(pos_)] = x;
        int read = pos_ + 1;
        if (read > delay_)
            read = 0;
        const double out = buf_[static_cast<std::size_t>(read)];
        pos_ = read;
        return out;
    }

  private:
    std::array<double, MaxD + 1> buf_{};
    int delay_ = 0;
    int pos_ = 0;
};

} // namespace cr::detail
