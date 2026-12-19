// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "so/spectrum.h"

#include <hba/dsp/bark_bands.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace so {

inline constexpr int kControlBlock = 32;
inline constexpr int kMaxBlock = 4 * kControlBlock;

struct VoiceBlock {
    std::array<float, kMaxBlock> left{}, right{}, anchor{};
};

class PartialBank {
    struct State {
        double phase = 0.;
        float left = 0.f, right = 0.f, noise = 0.f, hz = 0.f;
    };
    std::array<State, kPartials> states_{};
    hba::dsp::XorShift32 random_;
    std::size_t previousCount_ = 0;

    // Sample the unit-variance lowpass noise once a control interval and interpolate
    // it at audio rate. The pole follows the width of the partial's critical band.
    struct NoiseBands {
        struct Pole {
            float a, gain, trim;
        };
        std::array<Pole, hba::dsp::kBarkCount> poles;
        explicit NoiseBands(float grain, float dt) noexcept HBA_NONBLOCKING {
            const auto& edges = hba::dsp::kBarkEdgesHz;
            for (std::size_t i = 0; i < poles.size(); ++i) {
                const float width = static_cast<float>(edges[i + 1] - edges[i]);
                const float bw = std::min(.24f / dt, width * (.02f + .78f * grain * grain));
                const float a = std::exp(-static_cast<float>(hba::dsp::kTwoPi) * bw * dt);
                poles[i] = {a, std::sqrt(3.f * (1.f - a * a)), std::sqrt(3.f / (2.f + a))};
            }
        }
        const Pole& at(float hz) const noexcept HBA_NONBLOCKING {
            const auto& edges = hba::dsp::kBarkEdgesHz;
            std::size_t lo = 0, hi = poles.size() - 1;
            while (lo < hi) {
                const auto mid = (lo + hi) / 2;
                if (hz > edges[mid + 1])
                    lo = mid + 1;
                else
                    hi = mid;
            }
            return poles[lo];
        }
    };

    // One turn reduced to [-pi/2, pi/2]. The first omitted term is < 7e-10.
    static float sine(double phase) noexcept HBA_NONBLOCKING {
        double t = phase - std::floor(phase + .5);
        t = std::copysign(.25 - std::abs(std::abs(t) - .25), t);
        const double x = t * hba::dsp::kTwoPi, u = x * x;
        double f = 1. / 6227020800.;
        f = f * u - 1. / 39916800.;
        f = f * u + 1. / 362880.;
        f = f * u - 1. / 5040.;
        f = f * u + 1. / 120.;
        f = f * u - 1. / 6.;
        return static_cast<float>(x * (1. + u * f));
    }

    using Four = float __attribute__((vector_size(16)));
    static float sum(const Four& v) noexcept HBA_NONBLOCKING { return (v[0] + v[1]) + (v[2] + v[3]); }

  public:
    PartialFrame frame;

    void start(const spectral::Lattice& lattice, std::uint32_t seed) noexcept HBA_NONBLOCKING {
        previousCount_ = 0;
        random_.seed(seed);
        for (std::size_t i = 0; i < states_.size(); ++i)
            states_[i] = {lattice.rows[i].phase};
    }

    void render(const spectral::Lattice& lattice, const Params& p, float orbit, std::size_t n, double rate,
                VoiceBlock& out) noexcept HBA_NONBLOCKING {
        const float dt = static_cast<float>(static_cast<double>(n) / rate);
        const float step = 1.f / static_cast<float>(n);
        const NoiseBands bands(p[ParamId::grain], dt);
        const float coherent = std::sqrt(1.f - p[ParamId::breath]);
        const float diffuse = std::sqrt(p[ParamId::breath]);
        // A line leaving the passband finishes its ramp at the last valid frequency.
        const auto count = std::max(previousCount_, frame.count);
        const bool onset = previousCount_ == 0;
        previousCount_ = frame.count;
        auto& anchor = states_[0];
        const float target = frame.harmonics[0];
        const float start = onset ? target : anchor.left;
        const float delta = (target - start) * step;
        if (frame.count > 0)
            anchor.hz = frame.fundamentalHz;
        const double inc = anchor.hz / rate;
        for (std::size_t j = 0; j < n; ++j) {
            out.anchor[j] =
                static_cast<float>(std::cos(hba::dsp::kTwoPi * anchor.phase)) * (start + delta * static_cast<float>(j));
            anchor.phase = hba::dsp::frac(anchor.phase + inc);
        }
        anchor.left = target;

        // Four independent magic circles fit one SIMD register. Re-seed the
        // staggered quadrature from exact phase when each new frequency arrives:
        // varying epsilon alone changes the radius, particularly near Nyquist.
        std::array<Four, kMaxBlock> l{}, r{};
        struct Group {
            std::array<float, 4> x, y, epsilon, left, right, dl, dr;
        };
        for (std::size_t base = 1; base < count; base += 8) {
            std::array<Group, 2> groups{};
            for (std::size_t offset = 0; offset < 8 && base + offset < count; ++offset) {
                auto& [x, y, epsilon, left, right, dl, dr] = groups[offset / 4];
                const auto lane = offset % 4;
                const auto i = base + offset;
                auto& s = states_[i];
                if (frame.harmonics[i] > 0.f)
                    s.hz = frame.frequencyHz[i];
                const double increment = s.hz / rate;
                const double half = .5 * increment;
                epsilon[lane] = 2.f * sine(half);
                x[lane] = sine(s.phase + .25);
                y[lane] = sine(s.phase + half);
                s.phase = hba::dsp::frac(s.phase + static_cast<double>(n) * increment);
                const float pan = p[ParamId::width] * sine(orbit + lattice.rows[i].pan);
                const auto& pole = bands.at(s.hz);
                s.noise = pole.a * s.noise + pole.gain * static_cast<float>(random_.nextBipolar());
                const float noise = s.noise * pole.trim;
                const float a = frame.harmonics[i] * (coherent + diffuse * noise);
                const float nextL = a * std::sqrt(1.f - pan), nextR = a * std::sqrt(1.f + pan);
                left[lane] = onset ? nextL : s.left;
                right[lane] = onset ? nextR : s.right;
                dl[lane] = (nextL - left[lane]) * step;
                dr[lane] = (nextR - right[lane]) * step;
                s.left = nextL;
                s.right = nextR;
            }
            struct Circles {
                Four x, y, epsilon, left, right, dl, dr;
                void step(Four& lSum, Four& rSum) noexcept HBA_NONBLOCKING {
                    lSum += x * left;
                    rSum += x * right;
                    x -= epsilon * y;
                    y += epsilon * x;
                    left += dl;
                    right += dr;
                }
            };
            auto lo = std::bit_cast<Circles>(groups[0]);
            auto hi = std::bit_cast<Circles>(groups[1]);
            for (std::size_t j = 0; j < n; ++j) {
                lo.step(l[j], r[j]);
                hi.step(l[j], r[j]);
            }
        }
        for (std::size_t j = 0; j < n; ++j) {
            out.left[j] = sum(l[j]);
            out.right[j] = sum(r[j]);
        }
    }
};
} // namespace so
