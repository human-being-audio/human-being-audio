// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the control tick made last, kept so that it is made again only for inputs it was not made from, bit for bit.
// Every function kept here is pure, so a kept result is the one making it again would give.
#pragma once

#include "pf/cubes.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace pf::dsp {

// f(x) for the last x it was made for.
template <class T> class Memo {
  public:
    template <class F> const T& of(double x, F&& f) noexcept HBA_NONBLOCKING {
        const auto bits = std::bit_cast<std::uint64_t>(x);
        if (!made_ || bits != in_) {
            value_ = f(x);
            in_ = bits;
            made_ = true;
        }
        return value_;
    }

    // For a result that depends on more than x (the sample rate).
    void forget() noexcept HBA_NONBLOCKING { made_ = false; }

  private:
    T value_{};
    std::uint64_t in_ = 0;
    bool made_ = false;
};

inline bool sameBits(const SectionSpec& a, const SectionSpec& b) noexcept HBA_NONBLOCKING {
    using Bits = std::array<std::uint32_t, 4>;
    return std::bit_cast<Bits>(a) == std::bit_cast<Bits>(b);
}

// A section value smoothed in the log domain: the log of what it is given, one-pole smoothed, and its exp. The log
// and the exp are taken from the last tick when their inputs are the same, or from `twin`, the other channel's same
// value already stepped this tick, when the input is the same there (every Q, and every frequency at zero Spread).
class LogSmoother {
  public:
    void reset() noexcept HBA_NONBLOCKING { smoother_.reset(); }

    float step(float value, double coef, const LogSmoother* twin) noexcept HBA_NONBLOCKING {
        const auto in = std::bit_cast<std::uint32_t>(value);
        if (!made_ || in != in_) {
            log_ =
                twin != nullptr && twin->made_ && twin->in_ == in ? twin->log_ : std::log(static_cast<double>(value));
            in_ = in;
        }
        const double smoothed = smoother_.step(log_, coef);
        const auto at = std::bit_cast<std::uint64_t>(smoothed);
        if (!made_ || at != at_) {
            out_ =
                twin != nullptr && twin->made_ && twin->at_ == at ? twin->out_ : static_cast<float>(std::exp(smoothed));
            at_ = at;
        }
        made_ = true;
        return out_;
    }

  private:
    hba::dsp::Smoother smoother_{};
    double log_ = 0.0;
    float out_ = 0.0f;
    std::uint32_t in_ = 0;
    std::uint64_t at_ = 0;
    bool made_ = false;
};

} // namespace pf::dsp
