// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The space's rules that the engine plays and the editor draws.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>

namespace vn::space {

// How long the shimmer room rings at Size (0..1): seconds for its tail to fall 60 dB.
inline double roomDecaySeconds(double size) noexcept HBA_NONBLOCKING {
    const double s = std::clamp(size, 0.0, 1.0);
    return 0.35 + 7.65 * s * s;
}

// The dub delay's feedback as the engine holds it.
inline constexpr double kMaxDelayFeedback = 0.95;

} // namespace vn::space
