// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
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

// The sine, transient and noise shares of `count` bins, from each bin's median over time and its median over frequency:
// raised cosines of each one's part of their sum, and what they leave. They sum to one at every bin, and Focus narrows
// the transitions. The two parts sum to one and a share starts past 0.62 of it, so one of the two is always none and
// one cosine a bin serves both. The library's cosine has a pass of its own, so that the rest vectorises. The outputs
// may be the inputs.
inline void stnMasks(const float* overTime, const float* overFrequency, std::size_t count, float focus01, float* sines,
                     float* transients, float* noise) noexcept HBA_NONBLOCKING {
    const float focus = std::clamp(focus01, 0.0f, 1.0f);
    const float from = 0.62f + 0.14f * focus;
    const float to = 0.84f + 0.08f * focus;
    const float span = std::max(to - from, 0.04f);
    constexpr std::size_t strip = 64;
    std::array<float, strip> lead, part, angle, cosine;
    for (std::size_t first = 0; first < count; first += strip) {
        const std::size_t n = std::min(strip, count - first);
        const float* h = overTime + first;
        const float* v = overFrequency + first;
        for (std::size_t j = 0; j < n; ++j) {
            lead[j] = h[j] - v[j];
            part[j] = (h[j] > v[j] ? h[j] : v[j]) / (h[j] + v[j] + 1.0e-12f);
            angle[j] = 3.14159265358979323846f * ((part[j] - from) / span);
        }
        for (std::size_t j = 0; j < n; ++j)
            cosine[j] = part[j] > from && part[j] < to ? std::cos(angle[j]) : 0.0f;
        for (std::size_t j = 0; j < n; ++j) {
            const float rising = 0.5f - 0.5f * cosine[j];
            const float share = part[j] <= from ? 0.0f : part[j] >= to ? 1.0f : rising;
            sines[first + j] = lead[j] > 0.0f ? share : 0.0f;
            transients[first + j] = lead[j] > 0.0f ? 0.0f : share;
            noise[first + j] = 1.0f - share;
        }
    }
}

// The three shares of one bin.
inline std::array<float, 3> stnFuzzyMasks(float overTime, float overFrequency, float focus01) noexcept HBA_NONBLOCKING {
    std::array<float, 3> shares{};
    stnMasks(&overTime, &overFrequency, 1, focus01, &shares[0], &shares[1], &shares[2]);
    return shares;
}

} // namespace hba::dsp
