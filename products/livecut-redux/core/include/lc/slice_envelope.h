// SPDX-License-Identifier: GPL-3.0-or-later
// The slice amplitude envelope and per-repeat decay: one pure math header read by LivePlayer, FractureReader,
// PhrasePlanner and the Slice page's interactive envelope picture, so what the editor draws is what plays.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace lc {

// How a slice's Attack and Release ramps bend between 0 and 1.
enum class SliceCurve : std::uint8_t { smooth, tight, linear };

// Every setting of the slice amplitude envelope, in milliseconds.
struct SliceEnvelope {
    double declickMs = 3.0; // 0..25: overlap crossfade & micro-fade floor
    double attackMs = 0.0;  // 0..100: musical fade-in
    double releaseMs = 0.0; // 0..200: musical fade-out
    SliceCurve curve = SliceCurve::smooth;
    bool operator==(const SliceEnvelope&) const = default;
};

// Attack ramp for progress u in [0, 1] -> [0, 1], hitting exact 0 at 0 and exact 1 at 1.
inline float sliceAttackRamp(double u, SliceCurve curve) noexcept HBA_NONBLOCKING {
    if (u <= 0.0)
        return 0.0f;
    if (u >= 1.0)
        return 1.0f;
    switch (curve) {
    case SliceCurve::smooth:
        return static_cast<float>(0.5 - 0.5 * std::cos(std::numbers::pi * u));
    case SliceCurve::tight: {
        constexpr double k = 5.0;
        const double denom = 1.0 - std::exp(-k);
        return static_cast<float>((1.0 - std::exp(-k * u)) / denom);
    }
    case SliceCurve::linear:
        return static_cast<float>(u);
    }
    return static_cast<float>(u);
}

// Release ramp for progress u in [0, 1] -> [1, 0], hitting exact 1 at 0 and exact 0 at 1.
inline float sliceReleaseRamp(double u, SliceCurve curve) noexcept HBA_NONBLOCKING {
    if (u <= 0.0)
        return 1.0f;
    if (u >= 1.0)
        return 0.0f;
    switch (curve) {
    case SliceCurve::smooth:
        return static_cast<float>(0.5 + 0.5 * std::cos(std::numbers::pi * u));
    case SliceCurve::tight: {
        constexpr double k = 5.0;
        const double e = std::exp(-k);
        return static_cast<float>((std::exp(-k * u) - e) / (1.0 - e));
    }
    case SliceCurve::linear:
        return static_cast<float>(1.0 - u);
    }
    return static_cast<float>(1.0 - u);
}

// Slice amplitude envelope at sample `t` in [0, length) for attack and release lengths in samples.
// When both attackFrames and releaseFrames are 0, returns 1.0f on every sample (no 1-sample zero notch).
// When attackFrames + releaseFrames exceeds length, scales both proportionally so short rolls keep their peak.
inline float sliceEnvelope(int t, int attackFrames, int releaseFrames, int length,
                           SliceCurve curve) noexcept HBA_NONBLOCKING {
    if (length <= 0 || t < 0 || t >= length)
        return 0.0f;
    int a = std::max(attackFrames, 0);
    int r = std::max(releaseFrames, 0);
    if (a == 0 && r == 0)
        return 1.0f;
    if (length == 1)
        return 0.0f;
    if (a + r > length) {
        if (r == 0) {
            a = length;
        } else if (a == 0) {
            r = length;
        } else {
            const double scale = static_cast<double>(length) / static_cast<double>(a + r);
            a = static_cast<int>(std::floor(static_cast<double>(a) * scale));
            r = std::max(0, length - a);
        }
    }
    float gain = 1.0f;
    if (a > 0 && t < a)
        gain *= sliceAttackRamp(static_cast<double>(t) / static_cast<double>(a), curve);
    if (r > 0) {
        const int rem = length - 1 - t;
        if (rem < r)
            gain *= sliceReleaseRamp(static_cast<double>(r - rem) / static_cast<double>(r), curve);
    }
    return gain;
}

// Per-repeat gain multiplier in a block: 1.0 on the first hit, dropping up to -6 dB per step at 100% (floored at 0.05).
inline float repeatDecayGain(float repeatDecay, std::size_t repeatIndex) noexcept HBA_NONBLOCKING {
    if (!(repeatDecay > 0.0f) || repeatIndex == 0)
        return 1.0f;
    const float step = std::pow(0.5f, std::clamp(repeatDecay, 0.0f, 1.0f));
    return std::max(0.05f, std::pow(step, static_cast<float>(repeatIndex)));
}

} // namespace lc
