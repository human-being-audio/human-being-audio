// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tf/spectrum.h"

#include <hba/dsp/random.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>

namespace tf {

class Oscillator {
    static constexpr double kMaxMetalShift = *std::max_element(kMetalShifts.begin(), kMetalShifts.end());
    using Point = std::complex<double>;
    static Point unit(double angle) noexcept HBA_NONBLOCKING { return {std::cos(angle), std::sin(angle)}; }

    // Sum a skirt's harmonics 1..N analytically. On either side of the peak the amplitudes are
    // geometric with ratio q. Bringing both sums to the common denominator |1-qz|² leaves just
    // z^k and z^(k+1) at the centre, and two boundary terms that remove DC and everything past N.
    struct Slope {
        double q, a, b, dc, high;
        Point read(Point z, Point center, Point last) const noexcept HBA_NONBLOCKING {
            const double d = (1. - q) * (1. - q) + 2. * q * (1. - z.real());
            return (center * (a + b * z) - dc * (1. - q * z) - high * last * (z - q)) / d;
        }
    };
    struct Cluster {
        double k, scale, edge;
        Slope core, wing;
        void set(Peak peak, double hz, double limit) noexcept HBA_NONBLOCKING {
            const double n = std::floor(limit);
            if (n < 1.) {
                *this = {};
                return;
            }
            k = std::min(std::floor(peak.hz / hz), n);
            const Skirt shape(peak.skirt);
            struct Pair {
                double q, left, right;
            };
            auto make = [&](Slope& slope, double rate, double amount) noexcept HBA_NONBLOCKING {
                const double decay = rate / peak.bandwidth;
                const double q = std::exp(-decay * hz);
                const double a = amount * std::exp(-decay * std::abs(k * hz - peak.hz));
                const double b = amount * std::exp(-decay * std::abs((k + 1.) * hz - peak.hz));
                slope = {q, a - b * q, b - a * q, amount * std::exp(-decay * peak.hz),
                         n == k ? b : amount * std::exp(-decay * ((n + 1.) * hz - peak.hz))};
                return Pair{q, a, b};
            };
            const auto x = make(core, shape.inner, 1. - shape.blend);
            const auto y = make(wing, shape.outer, shape.blend);
            // The infinite series' power includes both skirts' cross term. Never make up the
            // energy lost by the top edge or amplify a peak that sits entirely between harmonics.
            auto power = [](Pair u, Pair v) noexcept HBA_NONBLOCKING {
                return (u.left * v.left + u.right * v.right) / (1. - u.q * v.q);
            };
            const double energy = power(x, x) + 2. * power(x, y) + power(y, y);
            scale = .25 * peak.voiced / std::sqrt(std::max(.18, energy));
            edge = (1. - (limit - n)) * profile(peak, n * hz);
        }

        Point read(Point z, Point center, Point last) const noexcept HBA_NONBLOCKING {
            return scale * (core.read(z, center, last) + wing.read(z, center, last) - edge * last);
        }
    };

    struct Air {
        hba::dsp::SvfCoefs filter;
        hba::dsp::SvfState state;
        hba::dsp::XorShift32 source{};
        double amplitude = 0., depth = 0.;
        void set(Peak peak, double friction, double modLevel, double rate) noexcept HBA_NONBLOCKING {
            const double center = noiseCenter(peak, friction, rate);
            filter = hba::dsp::SvfCoefs::make(center, std::clamp(center / (1.7 * peak.bandwidth), .6, 14.), rate);
            // Unit variance for white input with variance 1/3, independent of frequency, Q and sample rate.
            amplitude = .135 * peak.noise * std::sqrt(3. * filter.k / filter.a2);
            depth = modLevel * std::sqrt(3. * filter.k / filter.g);
        }
    };

    struct Frame {
        Peaks peaks{};
        std::array<Cluster, 8> clusters{};
        double last = 0., level = 0., buzz = 0., width = 0., index = 0.;

        void tune(double hz, double sampleRate, double ceiling) noexcept HBA_NONBLOCKING {
            const double limit = std::min(.45 * sampleRate, ceiling) / hz;
            last = std::max(0., std::floor(limit));
            for (std::size_t i = 0; i < peaks.size(); ++i)
                clusters[i].set(peaks[i], hz, limit);
        }
    };
    Frame now_{}, old_{};
    std::array<Air, 8> air_{};
    std::array<Routing, 8> routes_{};
    std::array<Point, 8> rotations_{}, steps_{};
    double phase_ = 0., noiseL_ = 0., noiseR_ = 0., step_ = 1., blend_ = 1.;
    double ceiling_ = 0.;
    bool started_ = false;

  public:
    void reset(int seed) noexcept HBA_NONBLOCKING {
        phase_ = noiseL_ = noiseR_ = 0.;
        started_ = false;
        for (std::size_t i = 0; i < air_.size(); ++i) {
            air_[i].source.seed(0xB71C11E1u + static_cast<std::uint32_t>(seed) * 0x9E3779B9u +
                                static_cast<std::uint32_t>(i) * 0xA1DE7ACDu);
            air_[i].state.reset();
            constexpr std::array<Point, 4> phases{Point{1., 0.}, {0., 1.}, {-1., 0.}, {0., -1.}};
            rotations_[i] = phases[i % phases.size()];
        }
    }

    void update(const Params& p, Articulation art, double fundamentalHz, double sampleRate, int samples,
                double ageSeconds) noexcept HBA_NONBLOCKING {
        const double hz = std::max(fundamentalHz, 1.);
        const double shift = hz * p[ParamId::metal];
        ceiling_ = std::max(0., .5 * sampleRate - shift * kMaxMetalShift);
        old_ = now_;
        now_.peaks = formants(p, art, ageSeconds);
        now_.tune(hz, sampleRate, ceiling_);
        now_.level = art.level;
        now_.buzz = p[ParamId::buzz] * (1. - .8 * art.breath);
        now_.width = p[ParamId::width];
        now_.index = 1.65 * p[ParamId::index] * p[ParamId::index];
        const double friction = frictionScale(p[ParamId::friction]);
        const double beat = hba::dsp::kTwoPi * shift / sampleRate;
        for (std::size_t i = 0; i < now_.peaks.size(); ++i) {
            const int pair = static_cast<int>(i);
            air_[i].set(now_.peaks[i], friction, p[operatorParam(pair, OperatorField::noise)], sampleRate);
            routes_[i] = routing(pair, p[ParamId::algorithm]);
            steps_[i] = unit(beat * kMetalShifts[i]);
        }
        if (!started_) {
            old_ = now_;
            started_ = true;
        }
        blend_ = 0.;
        step_ = 1. / std::max(1, samples);
    }

    void tick(double fundamentalHz, double sampleRate, double& left, double& right,
              double& sub) noexcept HBA_NONBLOCKING {
        const double increment = fundamentalHz / sampleRate;
        phase_ = hba::dsp::frac(phase_ + increment);
        const double angle = phase_ * hba::dsp::kTwoPi;
        const auto z = unit(angle);
        // A bend or short glide can outrun both frames' guard bands during a crossfade.
        if (old_.last * fundamentalHz > ceiling_)
            old_.tune(fundamentalHz, sampleRate, ceiling_);
        if (now_.last * fundamentalHz > ceiling_)
            now_.tune(fundamentalHz, sampleRate, ceiling_);
        const auto last = unit(now_.last * angle);
        const auto previous = old_.last == now_.last ? last : unit(old_.last * angle);
        blend_ = std::min(1., blend_ + step_);
        auto mix = [this](double a, double b) noexcept HBA_NONBLOCKING { return a + blend_ * (b - a); };
        const double level = mix(old_.level, now_.level);
        const double width = mix(old_.width, now_.width);
        const double index = mix(old_.index, now_.index);
        std::array<double, 8> phaseFM{};
        constexpr std::array pan{0., .34, -.54, .68, -.84, .98, -.96, .8};
        double hiss = 0., hissSide = 0.;
        for (std::size_t i = 0; i < air_.size(); ++i) {
            auto& a = air_[i];
            double band, low;
            a.state.tick(a.filter, a.source.nextBipolar(), band, low);
            const double unvoiced = a.amplitude * band;
            hiss += unvoiced;
            hissSide += pan[i] * unvoiced;
            // The TPT integrator advances by exactly 2g times the band signal each sample.
            // Using that integral for FM preserves the sub's pitch without a separate drifting accumulator.
            phaseFM[i] = a.depth * a.state.ic2;
        }

        const double cut = .45 / std::max(increment, 1.e-10);
        auto fade = [cut](int harmonic) noexcept HBA_NONBLOCKING { return std::clamp(cut - harmonic, 0., 1.); };
        sub = level * z.imag() * fade(1);
        const Point second = z * z;
        const double pulse = .22 * z.imag() * fade(1) + .114 * second.imag() * fade(2) +
                             .073 * (second * z).imag() * fade(3) + .041 * (second * second).imag() * fade(4);
        double mid = pulse * mix(old_.buzz, now_.buzz), side = 0.;
        for (std::size_t i = 0; i < air_.size(); ++i) {
            const auto& a = old_.clusters[i];
            const auto& b = now_.clusters[i];
            const auto center = unit(b.k * angle);
            const auto first = a.read(z, a.k == b.k ? center : unit(a.k * angle), previous);
            const auto target = b.read(z, center, last);
            const auto route = routes_[i];
            const double u = phaseFM[static_cast<std::size_t>(route.from)];
            const double v = phaseFM[static_cast<std::size_t>(route.to)];
            const double fm = index * (u + (v - u) * route.mix);
            // Unit-length rotation by atan(fm) bounds the excursion to a quarter cycle.
            rotations_[i] *= steps_[i];
            const Point voice =
                (first + blend_ * (target - first)) * rotations_[i] * Point(1., fm) / std::sqrt(1. + fm * fm);
            mid += voice.imag();
            side += pan[i] * voice.real();
        }
        noiseL_ = level * (hiss + width * hissSide);
        noiseR_ = level * (hiss - width * hissSide);
        left = noiseL_ + level * (mid + width * side);
        right = noiseR_ + level * (mid - width * side);
    }
    double noiseLeft() const noexcept HBA_NONBLOCKING { return noiseL_; }
    double noiseRight() const noexcept HBA_NONBLOCKING { return noiseR_; }
};
} // namespace tf
