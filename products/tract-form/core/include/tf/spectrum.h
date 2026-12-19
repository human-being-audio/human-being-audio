// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tf/fseq.h"

#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tf {

struct Peak {
    double hz, bandwidth, skirt, voiced, noise;
};
using Peaks = std::array<Peak, 8>;

inline constexpr std::array kMetalShifts{0., .084, -.173, .347, -.28, .421, -.392, .208};
inline double frictionScale(float position) noexcept HBA_NONBLOCKING { return std::exp2(3. * (position - .45)); }
inline double noiseCenter(Peak peak, double friction, double sampleRate) noexcept HBA_NONBLOCKING {
    return std::clamp(peak.hz * friction, 95., .36 * sampleRate);
}

struct Routing {
    int from, to;
    double mix;
};

inline Routing routing(int carrier, double algorithm) noexcept HBA_NONBLOCKING {
    const std::array<int, 4> path{carrier, (carrier + 1) % 8, 7 - carrier, 0};
    const double t = 3. * std::clamp(algorithm, 0., 1.);
    const auto i = std::min(std::size_t{2}, static_cast<std::size_t>(t));
    return {path[i], path[i + 1], t - static_cast<double>(i)};
}

// Both slopes pass through the same half-power contour in combination.
// Thus the skirt can reach further without changing the -3 dB width.
struct Skirt {
    static constexpr double outer = .25;
    double inner, blend;
    explicit Skirt(double shape) noexcept HBA_NONBLOCKING : inner(hba::dsp::kLn2 + 1.15 * shape) {
        const double atEdge = std::exp(-.5 * inner);
        blend = (hba::dsp::kButterworthQ - atEdge) / (std::exp(-.5 * outer) - atEdge);
    }
};

inline double profile(Peak peak, Skirt shape, double hz) noexcept HBA_NONBLOCKING {
    const double x = std::abs(hz - peak.hz) / peak.bandwidth;
    return (1. - shape.blend) * std::exp(-x * shape.inner) + shape.blend * std::exp(-x * shape.outer);
}

inline double profile(Peak peak, double hz) noexcept HBA_NONBLOCKING { return profile(peak, Skirt(peak.skirt), hz); }

// Move across the front/back axis at each jaw height, then between heights.
// The five landmarks are the same vowel measurements as the studio vowel filter.
inline Peaks formants(const Params& p, Articulation art, double ageSeconds = 60.) noexcept HBA_NONBLOCKING {
    constexpr auto& vowels = hba::dsp::VowelFilter::kFormants;
    const double j = art.jaw;
    const double t = art.tongue;
    std::array<double, 8> centers{
        0., 0., 0., 3230. + 350. * t, 4080. + 520. * j, 5160. + 600. * t, 6570. + 440. * j, 7980. + 890. * t};
    for (std::size_t i = 0; i < 3; ++i) {
        const double closed = vowels[4][i] + (vowels[2][i] - vowels[4][i]) * ((t - .09) / .86);
        const double mid = vowels[3][i] + (vowels[1][i] - vowels[3][i]) * ((t - .03) / .70);
        const double open = vowels[0][i] + (t - .24) * std::array{20., 870., 220.}[i];
        centers[i] = j < .53 ? mid + (closed - mid) * ((.53 - j) / .46) : mid + (open - mid) * ((j - .53) / .42);
    }

    constexpr std::array levels{1., .65, .34, .21, .135, .092, .057, .037};
    constexpr std::array aspiration{.22, .38, .55, .51, .5, .46, .42, .36};
    const double tilt = std::exp2((p[ParamId::air] - .4) * .65);
    const double shift = std::exp2((p[ParamId::throat] - .5) * 1.35);
    const double breadth = std::exp2((.5 - p[ParamId::focus]) * 3.);
    const double breath = art.breath + p[ParamId::attackNoise] * std::exp(-38. * ageSeconds);
    const double voice = 1. - .86 * art.breath * art.breath;
    double brightness = 1.;
    Peaks peaks{};
    for (std::size_t i = 0; i < peaks.size(); ++i) {
        auto read = [&](OperatorField field) noexcept HBA_NONBLOCKING {
            return p[operatorParam(static_cast<int>(i), field)];
        };
        peaks[i] = {centers[i] * shift * std::exp2(read(OperatorField::center) / 12.),
                    read(OperatorField::bandwidth) * breadth, read(OperatorField::skirt),
                    voice * levels[i] * brightness * read(OperatorField::voiced),
                    breath * aspiration[i] * read(OperatorField::noise)};
        brightness *= tilt;
    }
    return peaks;
}
} // namespace tf
