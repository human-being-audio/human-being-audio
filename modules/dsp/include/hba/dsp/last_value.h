// SPDX-License-Identifier: GPL-3.0-or-later
// A law's last answer, kept: worked out again only when what it is asked about changes. A coefficient read on every
// sample then costs a comparison while nothing moves it, and has the same bits either way.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <type_traits>

namespace hba::dsp {

// `Count` numbers in, a T out: `kept(law, x...)` is `law(x...)`. Each place that asks keeps its own and asks it one
// law: the numbers are compared, the law is not.
template <int Count = 1, class T = double> class LastValue {
  public:
    template <class Law, class... Numbers>
    const T& operator()(const Law& law, Numbers... numbers) noexcept HBA_NONBLOCKING {
        static_assert(sizeof...(Numbers) == Count);
        static_assert(std::is_empty_v<Law> || std::is_function_v<Law>,
                      "A law that captures anything answers from a number the key does not have, and its answer goes "
                      "stale when that number moves. Pass it as an argument.");
        static_assert((fitsDouble<Numbers> && ...), "The key holds doubles: pass a number that fits one exactly.");
        const std::uint64_t asked[Count]{std::bit_cast<std::uint64_t>(static_cast<double>(numbers))...};
        bool same = known_;
        for (int i = 0; i < Count; ++i)
            same = same && asked[i] == asked_[i];
        if (!same) {
            for (int i = 0; i < Count; ++i)
                asked_[i] = asked[i];
            value_ = law(numbers...);
#ifndef HBA_HELD_LAWS_AFRESH // a product's tests compare its engine with one that asks every time
            known_ = true;
#endif
        }
        return value_;
    }

    // The last answer, without asking again.
    [[nodiscard]] const T& value() const noexcept HBA_NONBLOCKING { return value_; }

  private:
    template <class Number>
    static constexpr bool fitsDouble =
        std::is_floating_point_v<Number> ? sizeof(Number) <= sizeof(double) : sizeof(Number) < sizeof(double);

    // The numbers' bits, so a NaN is asked about once, and +0 and -0 apart.
    std::uint64_t asked_[Count]{};
    T value_{};
    bool known_ = false;
};

// One function of one number, kept.
template <class Law> class Kept {
  public:
    double operator()(double x) noexcept HBA_NONBLOCKING { return last_(Law{}, x); }

  private:
    LastValue<> last_{};
};

namespace laws {
struct Exp {
    double operator()(double x) const noexcept HBA_NONBLOCKING { return std::exp(x); }
};
struct Exp2 {
    double operator()(double x) const noexcept HBA_NONBLOCKING { return std::exp2(x); }
};
struct Tan {
    double operator()(double x) const noexcept HBA_NONBLOCKING { return std::tan(x); }
};
} // namespace laws

using LastExp = Kept<laws::Exp>;
using LastExp2 = Kept<laws::Exp2>;
using LastTan = Kept<laws::Tan>;

} // namespace hba::dsp
