// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sampler.h"
#include <algorithm>
#include <cmath>

namespace kd {
// Kit worker only. The pad's family is the reference, so repeated replacements
// cannot accumulate gain changes. The fader, velocity and envelope stay downstream.
inline float matchedGain(Audition hit, std::size_t family) {
    // The six drum pads keep their own targets. Percussion sits with the clap; pitched one-shots near the tom.
    constexpr std::array<float, kLabels> targetsDb{-25.f, -28.5f, -31.f, -35.f, -33.f, -27.f, -31.f, -27.f, -30.f,
                                                   -32.f, -30.f,  -30.f, -31.f, -31.f, -30.f, -27.f, -31.f};
    if (family >= kLabels || hit.left.empty() || !(hit.sourceRate >= 8000 && hit.sourceRate <= 768000))
        return hit.gain;
    if (hit.right.empty())
        hit.right = hit.left;
    if (hit.left.size() != hit.right.size())
        return hit.gain;
    const auto amplitude = [&](std::size_t i) { return std::max(std::abs(hit.left[i]), std::abs(hit.right[i])); };
    float peak = 0;
    for (std::size_t i = 0; i < hit.left.size(); ++i)
        peak = std::max(peak, amplitude(i));
    if (!(peak > 1.e-6f) || !std::isfinite(peak))
        return hit.gain;

    // Integrate the stereo hit on a fixed time base. The first 250 ms
    // carry full weight. Let a longer tail contribute progressively less.
    std::size_t start = 0;
    while (start < hit.left.size() && amplitude(start) < .01f * peak)
        ++start;
    const auto end = std::min(hit.left.size(), start + static_cast<std::size_t>(hit.sourceRate));
    double energy = 0;
    const double dt = 1. / hit.sourceRate;
    for (std::size_t i = start; i < end; ++i) {
        const double l = hit.left[i], r = hit.right[i];
        const double t = static_cast<double>(i - start) * dt;
        const double weight = 1. - .8 * std::max(0., t - .25);
        energy += .5 * (l * l + r * r) * weight;
    }
    const double power = energy * dt;
    if (!(power > 0) || !std::isfinite(power))
        return hit.gain;
    const auto target = std::pow(10.f, targetsDb[family] / 20.f);
    const auto scale = static_cast<float>(target / std::sqrt(power));
    // -18 to +6 dB from the recording, with source peak headroom taking priority.
    // Leave extra room for coincident claps and hats. A high-crest snare
    // needs more peak room than a pad that plays underneath it.
    constexpr std::array<float, kLabels> ceiling{.56f, .64f, .4f, .36f, .45f, .5f, .4f,  .56f, .5f,
                                                 .5f,  .5f,  .5f, .5f,  .5f,  .5f, .56f, .5f};
    return std::min(std::clamp(scale, .12589254f, 1.9952623f), ceiling[family] / peak);
}
} // namespace kd
