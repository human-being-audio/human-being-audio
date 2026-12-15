// SPDX-License-Identifier: GPL-3.0-or-later
// Small stateless helpers shared across the cutting engine.
#pragma once

#include "hba/dsp/control.h"
#include "hba/dsp/nonblocking.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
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

// juce::SmoothedValue<float, Linear>, sample for sample: the same float step, and a new target
// within float epsilon of the old one ignored, so saved sessions play as they always have. JUCE's
// setTargetValue keeps a jassert that calls juce::logAssertion, which no nonblocking function may call.
class LinearSmoother {
  public:
    explicit LinearSmoother(float initial) noexcept : current(initial), target(initial) {}

    void reset(double sampleRate, double rampSeconds) noexcept HBA_NONBLOCKING {
        stepsToTarget = static_cast<int>(std::floor(rampSeconds * sampleRate));
        setCurrentAndTargetValue(target);
    }

    void setCurrentAndTargetValue(float value) noexcept HBA_NONBLOCKING {
        target = current = value;
        countdown = 0;
    }

    void setTargetValue(float value) noexcept HBA_NONBLOCKING {
        if (approximatelyEqual(value, target))
            return;
        if (stepsToTarget <= 0) {
            setCurrentAndTargetValue(value);
            return;
        }
        target = value;
        countdown = stepsToTarget;
        step = (target - current) / static_cast<float>(countdown);
    }

    float getNextValue() noexcept HBA_NONBLOCKING {
        if (countdown <= 0)
            return target;
        --countdown;
        if (countdown > 0)
            current += step;
        else
            current = target;
        return current;
    }

  private:
    static bool approximatelyEqual(float a, float b) noexcept HBA_NONBLOCKING {
        if (!(std::isfinite(a) && std::isfinite(b)))
            return std::equal_to<float>{}(a, b);
        const float diff = std::abs(a - b);
        return diff <= std::numeric_limits<float>::min() ||
               diff <= std::numeric_limits<float>::epsilon() * std::max(std::abs(a), std::abs(b));
    }

    float current;
    float target;
    float step = 0.0f;
    int countdown = 0;
    int stepsToTarget = 0;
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
