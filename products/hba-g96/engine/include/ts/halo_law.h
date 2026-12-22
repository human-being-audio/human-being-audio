// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Halo's laws: what engine/src/halo.h plays and the editor's Halo page draws.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace ts {

// Mutually prime architectural reflection times (23.7 .. 67.3 ms) for zero metallic periodicity.
inline constexpr std::array<double, 8> kHaloLineMs{23.71, 29.17, 34.93, 41.29, 47.83, 53.47, 60.11, 67.33};
inline constexpr double kHaloShimmerReturn = 0.45; // of the octave, heard as it is made
inline constexpr double kHaloShimmerFeed = 0.30;   // of the octave, sent round the lines again

// What is left after `seconds` of a sound that falls 60 dB in `decaySeconds`.
inline double haloFall(double seconds, double decaySeconds) noexcept HBA_NONBLOCKING {
    return std::pow(10.0, -3.0 * seconds / decaySeconds);
}

// The one-pole low-pass at Damp that every pass through a line goes through.
inline double haloDampCoef(double dampHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return 1.0 - std::exp(-hba::dsp::kTwoPi * std::clamp(dampHz, 500.0, 0.44 * sampleRate) / sampleRate);
}

inline double haloMeanLineSeconds() noexcept {
    double sum = 0.0;
    for (double ms : kHaloLineMs)
        sum += ms * 0.001;
    return sum / static_cast<double>(kHaloLineMs.size());
}

// How long a tone at `hz` takes to fall 60 dB: Decay, and what the low-pass takes off at each pass.
inline double haloDecaySeconds(double decaySeconds, double dampHz, double hz, double sampleRate) noexcept {
    const double a = haloDampCoef(dampHz, sampleRate), b = 1.0 - a;
    const double gain = a / std::sqrt(1.0 + b * b - 2.0 * b * std::cos(hba::dsp::kTwoPi * hz / sampleRate));
    return 60.0 / (60.0 / decaySeconds - 20.0 * std::log10(gain) / haloMeanLineSeconds());
}

// The octave's level beside the sound it is made from, `seconds` on: what is heard at once, and what each pass sends
// round again, which adds in power as the passes are out of step. The shifter's two Hann windows keep 3/4 of the power,
// and a side reads four of the eight lines, each at 1/sqrt(8).
inline double haloShimmerLevel(double shimmer01, double seconds) noexcept {
    const double passes = seconds / haloMeanLineSeconds();
    return shimmer01 * std::sqrt(0.75 * (kHaloShimmerReturn * kHaloShimmerReturn +
                                         0.5 * kHaloShimmerFeed * kHaloShimmerFeed * passes));
}

} // namespace ts
