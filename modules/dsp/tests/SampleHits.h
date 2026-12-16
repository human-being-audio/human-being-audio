// SPDX-License-Identifier: GPL-3.0-or-later
// Deterministic drum hits and a file of them for the sample engines' tests: a kick (a sine falling 150 -> 50 Hz),
// a snare (a 180 Hz tone under a noise burst) and a closed hat (a tick of differenced noise), each from silence.
#pragma once

#include <hba/dsp/sample_view.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace hba::dsp::test {

enum class Hit { kick, snare, hat };

inline constexpr std::array<Hit, 3> kHits{Hit::kick, Hit::snare, Hit::hat};

inline const char* hitName(Hit h) { return h == Hit::kick ? "kick" : h == Hit::snare ? "snare" : "hat"; }

struct Noise {
    std::uint32_t state;
    double next() {
        state = state * 1664525u + 1013904223u;
        return static_cast<double>(state >> 8) / 8388608.0 - 1.0;
    }
};

// Adds hit h to x from frame `at` (rate in Hz), its two sides slightly different when `stereo`.
inline void addHit(std::vector<float>& x, std::size_t at, double rate, Hit h, std::uint32_t seed = 1,
                   double gain = 1.0) {
    constexpr double pi = 3.14159265358979323846;
    Noise noise{seed * 2654435761u + 12345u};
    double phase = 0.0, last = 0.0;
    const double seconds = h == Hit::kick ? 0.45 : h == Hit::snare ? 0.3 : 0.06;
    const auto n = static_cast<std::size_t>(seconds * rate);
    for (std::size_t i = 0; i < n && at + i < x.size(); ++i) {
        const double t = static_cast<double>(i) / rate;
        double y = 0.0;
        if (h == Hit::kick) {
            const double f = 50.0 + 100.0 * std::exp(-t / 0.03);
            y = 0.9 * std::sin(phase) * std::exp(-t / 0.15);
            phase += 2.0 * pi * f / rate;
        } else if (h == Hit::snare) {
            y = 0.45 * std::sin(phase) * std::exp(-t / 0.06) + 0.45 * noise.next() * std::exp(-t / 0.04);
            phase += 2.0 * pi * 180.0 / rate;
        } else {
            const double w = noise.next();
            y = 0.6 * 0.5 * (w - last) * std::exp(-t / 0.008);
            last = w;
        }
        x[at + i] += static_cast<float>(gain * y);
    }
}

// One hit alone: `pre` seconds of silence, then the hit, then silence to `total` seconds.
inline std::vector<float> hitFile(Hit h, double rate, double pre = 0.05, double total = 0.6, std::uint32_t seed = 1) {
    std::vector<float> x(static_cast<std::size_t>(total * rate), 0.0f);
    addHit(x, static_cast<std::size_t>(pre * rate), rate, h, seed);
    return x;
}

// A bar of hits: kick, hat, snare, hat, kick, kick, snare, hat (onsets in `onsets`).
struct Loop {
    std::vector<float> left, right;
    std::vector<std::size_t> onsets;
    double rate = 48000.0;
};

inline Loop hitLoop(double rate = 48000.0) {
    Loop loop;
    loop.rate = rate;
    const std::array<std::pair<double, Hit>, 8> pattern{{{0.05, Hit::kick},
                                                         {0.30, Hit::hat},
                                                         {0.55, Hit::snare},
                                                         {0.80, Hit::hat},
                                                         {1.05, Hit::kick},
                                                         {1.30, Hit::kick},
                                                         {1.55, Hit::snare},
                                                         {1.80, Hit::hat}}};
    const auto n = static_cast<std::size_t>(2.0 * rate);
    loop.left.assign(n, 0.0f);
    loop.right.assign(n, 0.0f);
    std::uint32_t seed = 3;
    for (const auto& [at, h] : pattern) {
        const auto frame = static_cast<std::size_t>(at * rate);
        loop.onsets.push_back(frame);
        addHit(loop.left, frame, rate, h, seed, 1.0);
        addHit(loop.right, frame, rate, h, seed + 100, 0.9);
        ++seed;
    }
    return loop;
}

inline SampleView monoView(const std::vector<float>& x, double rate, float pitchHz = 0.0f) {
    SampleView v;
    v.channel = {x.data(), nullptr};
    v.channels = 1;
    v.frames = x.size();
    v.rate = rate;
    v.pitchHz = pitchHz;
    return v;
}

inline SampleView stereoView(const std::vector<float>& l, const std::vector<float>& r, double rate) {
    SampleView v;
    v.channel = {l.data(), r.data()};
    v.channels = 2;
    v.frames = std::min(l.size(), r.size());
    v.rate = rate;
    return v;
}

inline std::vector<float> sine(double hz, double rate, double seconds, double amplitude = 0.5) {
    std::vector<float> x(static_cast<std::size_t>(seconds * rate));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] =
            static_cast<float>(amplitude * std::sin(2.0 * 3.14159265358979323846 * hz * static_cast<double>(i) / rate));
    return x;
}

inline double rms(const float* x, std::size_t from, std::size_t to) {
    double s = 0.0;
    for (std::size_t i = from; i < to; ++i)
        s += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return to > from ? std::sqrt(s / static_cast<double>(to - from)) : 0.0;
}

inline double toDb(double x) { return 20.0 * std::log10(std::max(x, 1.0e-12)); }

} // namespace hba::dsp::test
