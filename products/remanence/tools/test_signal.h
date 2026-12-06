// SPDX-License-Identifier: AGPL-3.0-or-later
// Deterministic stereo test material for offline Remanence renders and macro auditing.
#pragma once

#include <hba/dsp/control.h>

#include <cmath>
#include <cstdint>
#include <vector>

namespace rm::tools {

inline void renderTestSignal(std::vector<float>& left, std::vector<float>& right, int numSamples, double sampleRate,
                             double bpm) {
    left.assign(static_cast<std::size_t>(numSamples), 0.0f);
    right.assign(static_cast<std::size_t>(numSamples), 0.0f);
    const double beatSec = 60.0 / bpm;
    std::uint32_t rng = 0x13579bdfu;
    auto nextNoise = [&]() {
        rng ^= rng << 13u;
        rng ^= rng >> 17u;
        rng ^= rng << 5u;
        return static_cast<double>(static_cast<std::int32_t>(rng)) / 2147483648.0;
    };

    for (int i = 0; i < numSamples; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        const double beatPos = std::fmod(t, 4.0 * beatSec) / beatSec;

        // Punchy sub kick on beats 0 and 2.5
        double kick = 0.0;
        for (double kb : {0.0, 2.5}) {
            const double dt = (beatPos - kb) * beatSec;
            if (dt >= 0.0 && dt < 0.28) {
                const double env = std::exp(-dt * 12.0);
                const double f = 48.0 + 115.0 * std::exp(-dt * 42.0);
                kick += 0.55 * env * std::sin(hba::dsp::kTwoPi * f * dt);
            }
        }

        // Crisp snare on beats 1 and 3
        double snare = 0.0;
        for (double sb : {1.0, 3.0}) {
            const double dt = (beatPos - sb) * beatSec;
            if (dt >= 0.0 && dt < 0.18) {
                const double body = std::exp(-dt * 24.0) * std::sin(hba::dsp::kTwoPi * 195.0 * dt);
                const double snap = std::exp(-dt * 38.0) * nextNoise();
                snare += 0.42 * (0.55 * body + 0.45 * snap);
            }
        }

        // Minor dub chord stab on beat 0.5 and 2.0 (ideal for tape echo & dub feedback!)
        double chordL = 0.0, chordR = 0.0;
        for (double cb : {0.5, 2.0}) {
            const double dt = (beatPos - cb) * beatSec;
            if (dt >= 0.0 && dt < 0.24) {
                const double env = std::exp(-dt * 15.0) * std::min(1.0, dt / 0.004);
                const double s1 = std::sin(hba::dsp::kTwoPi * 349.23 * dt);
                const double s2 = std::sin(hba::dsp::kTwoPi * 415.30 * dt);
                const double s3 = std::sin(hba::dsp::kTwoPi * 523.25 * dt);
                const double s4 = std::sin(hba::dsp::kTwoPi * 622.25 * dt);
                chordL += 0.26 * env * (0.4 * s1 + 0.3 * s2 + 0.2 * s3 + 0.1 * s4);
                chordR += 0.26 * env * (0.3 * s1 + 0.4 * s2 + 0.15 * s3 + 0.15 * s4);
            }
        }

        left[static_cast<std::size_t>(i)] = static_cast<float>(kick + snare + chordL);
        right[static_cast<std::size_t>(i)] = static_cast<float>(kick + snare + chordR);
    }
}

} // namespace rm::tools
