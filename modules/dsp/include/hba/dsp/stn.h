// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace hba::dsp {

namespace detail {

inline float median9(std::array<float, 9> v) noexcept HBA_NONBLOCKING {
    // Reverse the max operands so ties keep both original values, as in a conditional swap.
    const auto order = [](float& a, float& b) noexcept HBA_NONBLOCKING {
        const float low = std::min(a, b);
        b = std::max(b, a);
        a = low;
    };
    const auto sortThree = [&](float& a, float& b, float& c) noexcept HBA_NONBLOCKING {
        order(b, c);
        order(a, b);
        order(b, c);
    };
    sortThree(v[0], v[1], v[2]);
    sortThree(v[3], v[4], v[5]);
    sortThree(v[6], v[7], v[8]);

    // Only the largest low, the middle of the three middles and the smallest high can be fifth.
    v[6] = std::max(v[6], std::max(v[3], v[0]));
    sortThree(v[1], v[4], v[7]);
    v[2] = std::min(v[2], std::min(v[5], v[8]));
    sortThree(v[6], v[4], v[2]);
    return v[4];
}

} // namespace detail

// The two median filters of a sine/transient/noise split. Separate passes let the compiler process
// adjacent bins together. The forward FFT's scratch holds the current spectrum with its edges repeated.
template <std::size_t Bins, std::size_t Scratch>
void stnMedians(const std::array<std::array<float, Bins>, 9>& history, const std::array<float, Bins>& current,
                int numBins, std::array<float, Scratch>& scratch, std::array<float, Bins>& timeMedian,
                std::array<float, Bins>& freqMedian) noexcept HBA_NONBLOCKING {
    constexpr std::size_t radius = 4;
    static_assert(Scratch >= Bins + 2 * radius, "Use the full FFT scratch buffer for the padded median window");
    if (numBins <= 0 || static_cast<std::size_t>(numBins) > Bins)
        return;
    const auto count = static_cast<std::size_t>(numBins);
    for (std::size_t i = 0; i < radius; ++i) {
        scratch[i] = current.front();
        scratch[radius + count + i] = current[count - 1];
    }
    for (std::size_t k = 0; k < count; ++k)
        scratch[radius + k] = current[k];
    for (std::size_t k = 0; k < count; ++k) {
        std::array<float, 9> window{};
        for (std::size_t f = 0; f < window.size(); ++f)
            window[f] = history[f][k];
        timeMedian[k] = detail::median9(window);
    }
    for (std::size_t k = 0; k < count; ++k) {
        std::array<float, 9> window{};
        for (std::size_t i = 0; i < window.size(); ++i)
            window[i] = scratch[k + i];
        freqMedian[k] = detail::median9(window);
    }
}

} // namespace hba::dsp
