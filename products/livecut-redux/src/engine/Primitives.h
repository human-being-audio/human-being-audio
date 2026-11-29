// SPDX-License-Identifier: GPL-3.0-or-later
// Small stateless helpers shared across the cutting engine.
#pragma once

#include "hba/dsp/control.h"
#include "hba/dsp/nonblocking.h"

#include <cmath>
#include <cstdint>
#include <numbers>

namespace livecut::engine {

// SplitMix64's finaliser (Steele, Lea and Flood): a 64-bit bijection in which every
// input bit affects every output bit. Used as a stateless hash, never as an RNG stream,
// so tagged draws stay independent of the musical random generator.
constexpr std::uint64_t mix64(std::uint64_t x) noexcept HBA_NONBLOCKING {
    x = (x ^ (x >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    x = (x ^ (x >> 27)) * UINT64_C(0x94d049bb133111eb);
    return x ^ (x >> 31);
}

// A linear ramp that restarts only when its target changes, so callers can set the
// target every sample and still glide over exactly `samples` steps after a change.
struct TargetRamp : hba::dsp::Ramp {
    void setTarget(double end, std::uint32_t samples) noexcept HBA_NONBLOCKING {
        if (!(end < target || end > target))
            return;
        to(end, static_cast<int>(samples));
    }
    // At zero and staying there: the effect it scales is silent.
    bool restingAtZero() const noexcept HBA_NONBLOCKING {
        return !(value < 0.0 || value > 0.0) && !(target < 0.0 || target > 0.0);
    }
};

// Livecut's pan rotates the stereo pair: the input on the far side folds into the
// near channel as the cut moves away from centre. Gains for out = ll*L + rl*R (left)
// and out = lr*L + rr*R (right).
struct PanMatrix {
    float ll = 1, lr = 0, rl = 0, rr = 1;
};

inline PanMatrix panMatrix(float pan, float amp) noexcept HBA_NONBLOCKING {
    const auto angle = static_cast<double>(pan) * std::numbers::pi / 2.0;
    const auto gain = static_cast<double>(amp);
    return {static_cast<float>(gain * (pan < 0.0f ? 1.0 : std::cos(angle))),
            static_cast<float>(gain * (pan < 0.0f ? 0.0 : std::sin(angle))),
            static_cast<float>(gain * (pan > 0.0f ? 0.0 : -std::sin(angle))),
            static_cast<float>(gain * (pan > 0.0f ? 1.0 : std::cos(angle)))};
}

} // namespace livecut::engine
