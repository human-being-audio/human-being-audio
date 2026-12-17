// SPDX-License-Identifier: GPL-3.0-or-later
// Deterministic drum hits and a file of them for the sample engines' tests: a kick (a sine falling 150 -> 50 Hz),
// a snare (a 180 Hz tone under a noise burst) and a closed hat (a tick of differenced noise), each from silence.
#pragma once

#include <hba/dsp/sample_reader.h>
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

// Octave levels as a caller may make them (sample_view.h), from the whole file: each octave halved from the one
// above by a Kaiser-windowed low-pass reaching SampleReader::kLevelReach of its own samples, the furthest allowed.
struct Octaves {
    std::vector<std::vector<float>> level;
    void attach(SampleView& v) const {
        v.levels = static_cast<int>(level.size());
        for (std::size_t k = 0; k < level.size(); ++k)
            v.level[k] = {level[k].data(), level[k].data()};
    }
};

inline Octaves octaves(const std::vector<float>& x, int count) {
    constexpr int reach = SampleReader::kLevelReach;
    constexpr double pi = 3.14159265358979323846, beta = 8.0;
    // Its stop band starts at the lower rate's Nyquist.
    constexpr double cutoff = 0.25 - 2.5 / (2.0 * reach);
    std::vector<double> h(2 * reach + 1);
    double sum = 0.0;
    for (int t = -reach; t <= reach; ++t) {
        const double u = static_cast<double>(t) / (reach + 1);
        const double sinc = t == 0 ? 2.0 * cutoff : std::sin(2.0 * pi * cutoff * t) / (pi * t);
        const double w =
            sample_reader_detail::besselI0(beta * std::sqrt(1.0 - u * u)) / sample_reader_detail::besselI0(beta);
        sum += h[static_cast<std::size_t>(t + reach)] = sinc * w;
    }
    Octaves o;
    const std::vector<float>* above = &x;
    for (int k = 0; k < count; ++k) {
        const auto n = static_cast<long>(above->size());
        std::vector<float> y(static_cast<std::size_t>((n + 1) / 2));
        for (long j = 0; j < static_cast<long>(y.size()); ++j) {
            double acc = 0.0;
            for (int t = -reach; t <= reach; ++t) {
                const long i = 2 * j + t;
                if (i >= 0 && i < n)
                    acc += h[static_cast<std::size_t>(t + reach)] / sum * (*above)[static_cast<std::size_t>(i)];
            }
            y[static_cast<std::size_t>(j)] = static_cast<float>(acc);
        }
        o.level.push_back(std::move(y));
        above = &o.level.back();
    }
    return o;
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

// A held low wave, band-limited to 20 kHz: a saw, a square, a pulse of duty 0.15, or a Reese (two saws 24 cents
// apart).
enum class LowWave { saw, square, pulse, reese };

inline constexpr std::array<LowWave, 4> kLowWaves{LowWave::saw, LowWave::square, LowWave::pulse, LowWave::reese};

inline const char* lowWaveName(LowWave w) {
    return w == LowWave::saw ? "saw" : w == LowWave::square ? "square" : w == LowWave::pulse ? "pulse" : "reese";
}

// One period of wave w at hz (not a Reese), its harmonics below 20 kHz and 0.45 of the rate, in kLowWavePoints
// points and one more that closes it.
inline constexpr std::size_t kLowWavePoints = 8192;

inline std::vector<double> lowWavePeriod(LowWave w, double hz, double rate) {
    constexpr double pi = 3.14159265358979323846;
    const int top = static_cast<int>(std::min(20000.0, 0.45 * rate) / hz);
    std::vector<double> period(kLowWavePoints + 1, 0.0);
    for (std::size_t i = 0; i < kLowWavePoints; ++i) {
        const double x = 2.0 * pi * static_cast<double>(i) / static_cast<double>(kLowWavePoints);
        const double c1 = std::cos(x), s1 = std::sin(x);
        double c = 1.0, s = 0.0, y = 0.0;
        for (int k = 1; k <= top; ++k) {
            const double ck = c * c1 - s * s1;
            s = s * c1 + c * s1;
            c = ck;
            const double kk = static_cast<double>(k);
            if (w == LowWave::square)
                y += k % 2 == 1 ? 4.0 / (pi * kk) * s : 0.0;
            else if (w == LowWave::pulse)
                y += 2.0 / (pi * kk) * std::sin(pi * kk * 0.15) * c;
            else
                y += (k % 2 == 1 ? 2.0 : -2.0) / (pi * kk) * s;
        }
        period[i] = y;
    }
    period[kLowWavePoints] = period[0];
    return period;
}

// Adds wave w at hz from frame `at` to the end of x, at `amplitude` (each of a Reese's saws at 0.6 of it).
inline void addLowWave(std::vector<float>& x, std::size_t at, double rate, LowWave w, double hz, double amplitude) {
    const bool reese = w == LowWave::reese;
    const std::array<double, 2> tones{reese ? hz * std::pow(2.0, -12.0 / 1200.0) : hz,
                                      reese ? hz * std::pow(2.0, 12.0 / 1200.0) : 0.0};
    for (const double f : tones) {
        if (f == 0.0)
            continue;
        const std::vector<double> period = lowWavePeriod(reese ? LowWave::saw : w, f, rate);
        const double gain = reese ? 0.6 * amplitude : amplitude;
        for (std::size_t i = at; i < x.size(); ++i) {
            const double cycles = f * static_cast<double>(i - at) / rate;
            const double p = (cycles - std::floor(cycles)) * static_cast<double>(kLowWavePoints);
            const auto j = std::min(static_cast<std::size_t>(p), kLowWavePoints - 1);
            const double u = p - static_cast<double>(j);
            x[i] += static_cast<float>(gain * ((1.0 - u) * period[j] + u * period[j + 1]));
        }
    }
}

} // namespace hba::dsp::test
