// SPDX-License-Identifier: GPL-3.0-or-later
// How loud a click is: what a take of low, steady sines plays far above them. A control that steps the signal puts
// energy there that no settled setting does. No plug-in ships it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

namespace hba::core::test {

// The loudest sample of `take` above `hz` from sample `from` on, in dBFS, through a linear-phase high-pass. A sample
// that is not finite reads as infinitely loud.
inline double peakAboveDb(std::span<const float> take, double sampleRate, std::size_t from = 0, double hz = 5500.0) {
    constexpr int kTaps = 129;
    constexpr double kPi = std::numbers::pi;
    std::vector<double> lowPass(kTaps);
    double sum = 0.0;
    for (int i = 0; i < kTaps; ++i) {
        const double x = i - (kTaps - 1) / 2;
        const double turn = 2.0 * kPi * i / (kTaps - 1);
        const double window = 0.42 - 0.5 * std::cos(turn) + 0.08 * std::cos(2.0 * turn);
        const double edge = 2.0 * hz / sampleRate;
        lowPass[static_cast<std::size_t>(i)] = window * (x == 0.0 ? edge : std::sin(kPi * edge * x) / (kPi * x));
        sum += lowPass[static_cast<std::size_t>(i)];
    }
    double peak = 0.0;
    for (std::size_t end = std::max<std::size_t>(from, kTaps - 1); end < take.size(); ++end) {
        double low = 0.0;
        for (std::size_t k = 0; k < kTaps; ++k)
            low += lowPass[k] / sum * static_cast<double>(take[end - k]);
        const double high = std::abs(static_cast<double>(take[end - (kTaps - 1) / 2]) - low);
        if (!std::isfinite(high))
            return std::numeric_limits<double>::infinity();
        peak = std::max(peak, high);
    }
    return 20.0 * std::log10(std::max(peak, 1.0e-9));
}

} // namespace hba::core::test
