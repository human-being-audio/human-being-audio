// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/ensemble_space.h>

#include <algorithm>

namespace so {

// The normalised Hadamard and stereo read matrix each have norm one. Four
// sends at .35 per channel have norm .7, followed by the .85 cloud return.
// Bound all recirculations of the .62 diffuser as a geometric series.
constexpr double echoReturnBound(double diffusion) noexcept {
    const double direct = 1. - hba::dsp::HadamardCrystalEcho::kDirectFade * diffusion;
    return std::max(1., direct + (.7 * .85 * diffusion) / (1. - .62 * diffusion));
}

constexpr double echoFeedback(double requested, double diffusion) noexcept {
    return std::min(requested, .90 / echoReturnBound(diffusion));
}
} // namespace so
