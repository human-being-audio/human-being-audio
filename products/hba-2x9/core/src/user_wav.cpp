// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vl/user_wav.h"

#include <hba/dsp/control.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numeric>

namespace vl {

namespace {
constexpr std::size_t kCycleSamples = 2048;
constexpr std::size_t kMaxUnmarkedCycles = 256; // the most a wavetable file holds
constexpr std::size_t kMinCycleSamples = 16;
constexpr std::size_t kMaxCycleSamples = 65536;

std::size_t markedCycle(std::string_view clm) {
    constexpr std::string_view kMark = "<!>";
    if (!clm.starts_with(kMark))
        return 0;
    clm.remove_prefix(kMark.size());
    std::size_t cycle = 0;
    const auto read = std::from_chars(clm.data(), clm.data() + clm.size(), cycle);
    return read.ec == std::errc{} && cycle >= kMinCycleSamples && cycle <= kMaxCycleSamples ? cycle : 0;
}

double correlation(std::span<const float> a, std::span<const float> b) {
    const auto mean = [](std::span<const float> x) {
        return std::accumulate(x.begin(), x.end(), 0.0) / static_cast<double>(x.size());
    };
    const double ma = mean(a), mb = mean(b);
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double x = static_cast<double>(a[i]) - ma, y = static_cast<double>(b[i]) - mb;
        ab += x * y;
        aa += x * x;
        bb += y * y;
    }
    return aa > 0.0 && bb > 0.0 ? ab / std::sqrt(aa * bb) : 0.0;
}

bool readsAsCycles(std::span<const float> mono) {
    const std::size_t count = mono.size() / kCycleSamples;
    double back = 0.0, allowed = 0.0, onward = 0.0;
    std::vector<double> alike;
    for (std::size_t c = 0; c < count; ++c) {
        const auto cycle = mono.subspan(c * kCycleSamples, kCycleSamples);
        double largest = 0.0;
        for (std::size_t n = 1; n < kCycleSamples; ++n)
            largest = std::max(largest, std::abs(static_cast<double>(cycle[n]) - static_cast<double>(cycle[n - 1u])));
        if (c + 1u < count) { // the last cycle has no next: it goes by the step before
            onward = std::abs(static_cast<double>(mono[(c + 1u) * kCycleSamples]) - static_cast<double>(cycle.back()));
            alike.push_back(correlation(cycle, mono.subspan((c + 1u) * kCycleSamples, kCycleSamples)));
        }
        back += std::abs(static_cast<double>(cycle.front()) - static_cast<double>(cycle.back()));
        allowed += std::max(largest, onward);
    }
    const auto middle = alike.begin() + static_cast<std::ptrdiff_t>(alike.size() / 2u);
    std::nth_element(alike.begin(), middle, alike.end());
    return back <= 1.1 * allowed && *middle >= 0.5;
}

// One turn of a cosine and a sine, sampled.
struct Turn {
    explicit Turn(std::size_t samples) : cosine(samples), sine(samples) {
        for (std::size_t n = 0; n < samples; ++n) {
            const double angle = hba::dsp::kTwoPi * static_cast<double>(n) / static_cast<double>(samples);
            cosine[n] = std::cos(angle);
            sine[n] = std::sin(angle);
        }
    }
    std::vector<double> cosine, sine;
};

// The table evens every frame's level, so only the shape counts, and a session keeps nothing above full scale.
void keepWithinFullScale(std::vector<float>& samples) {
    float peak = 0.0f;
    for (float s : samples)
        peak = std::max(peak, std::abs(s));
    if (peak > 1.0f)
        for (float& s : samples)
            s /= peak;
}
} // namespace

std::size_t wavetableCycle(std::span<const float> mono, std::string_view clm) {
    if (const std::size_t cycle = markedCycle(clm); cycle > 0)
        return mono.size() >= cycle ? cycle : 0;
    const bool whole = mono.size() % kCycleSamples == 0 && mono.size() >= 2u * kCycleSamples &&
                       mono.size() <= kMaxUnmarkedCycles * kCycleSamples;
    return whole && readsAsCycles(mono) ? kCycleSamples : 0;
}

UserWav userWavFromCycles(std::span<const float> mono, std::size_t cycle) {
    const std::size_t count = mono.size() / cycle;
    const std::size_t harmonics = (std::min(cycle, kUserWavFrameSamples) - 1u) / 2u;
    const Turn in(cycle), out(kUserWavFrameSamples);
    UserWav wav{std::vector<float>(kMaxUserWavSamples), true};
    std::vector<double> source(cycle), frame(kUserWavFrameSamples);
    for (std::size_t f = 0; f < kUserWavFrames; ++f) {
        const double at =
            static_cast<double>(f) * static_cast<double>(count - 1u) / static_cast<double>(kUserWavFrames - 1u);
        const double position = count > kUserWavFrames ? std::round(at) : at;
        const auto first = static_cast<std::size_t>(position);
        const std::size_t second = std::min(first + 1u, count - 1u);
        const double between = position - static_cast<double>(first);
        for (std::size_t n = 0; n < cycle; ++n) {
            const double a = static_cast<double>(mono[first * cycle + n]);
            source[n] = a + between * (static_cast<double>(mono[second * cycle + n]) - a);
        }
        std::fill(frame.begin(), frame.end(), 0.0);
        for (std::size_t k = 1; k <= harmonics; ++k) {
            double re = 0.0, im = 0.0;
            for (std::size_t n = 0, turnAt = 0; n < cycle; ++n) {
                re += source[n] * in.cosine[turnAt];
                im += source[n] * in.sine[turnAt];
                turnAt += k;
                if (turnAt >= cycle)
                    turnAt -= cycle;
            }
            re *= 2.0 / static_cast<double>(cycle);
            im *= 2.0 / static_cast<double>(cycle);
            for (std::size_t n = 0; n < kUserWavFrameSamples; ++n) {
                const std::size_t turnAt = k * n % kUserWavFrameSamples;
                frame[n] += re * out.cosine[turnAt] + im * out.sine[turnAt];
            }
        }
        for (std::size_t n = 0; n < kUserWavFrameSamples; ++n)
            wav.samples[f * kUserWavFrameSamples + n] = static_cast<float>(frame[n]);
    }
    keepWithinFullScale(wav.samples);
    return wav;
}

UserWav userWavFromRecording(std::span<const float> mono) {
    if (mono.size() <= kMaxUserWavSamples)
        return {{mono.begin(), mono.end()}, false};
    UserWav wav{std::vector<float>(kMaxUserWavSamples), false};
    const double step = static_cast<double>(mono.size() - 1u) / static_cast<double>(kMaxUserWavSamples - 1u);
    // A Blackman-windowed sinc, cut off at the new Nyquist frequency: flat over the 128 harmonics the table keeps,
    // and what would fold back onto them is 70 dB down.
    constexpr double kReach = 8.0; // either side, in samples of the result
    for (std::size_t i = 0; i < kMaxUserWavSamples; ++i) {
        const double centre = static_cast<double>(i) * step;
        const auto first = static_cast<std::size_t>(std::max(0.0, std::ceil(centre - kReach * step)));
        const auto last = std::min(mono.size() - 1u, static_cast<std::size_t>(centre + kReach * step));
        double sum = 0.0, weights = 0.0;
        for (std::size_t n = first; n <= last; ++n) {
            const double x = (static_cast<double>(n) - centre) / step;
            const double turn = hba::dsp::kPi * x;
            const double sinc = std::abs(turn) < 1.0e-9 ? 1.0 : std::sin(turn) / turn;
            const double w = sinc * (0.42 + 0.5 * std::cos(turn / kReach) + 0.08 * std::cos(2.0 * turn / kReach));
            sum += w * static_cast<double>(mono[n]);
            weights += w;
        }
        wav.samples[i] = static_cast<float>(sum / weights);
    }
    keepWithinFullScale(wav.samples);
    return wav;
}

} // namespace vl
