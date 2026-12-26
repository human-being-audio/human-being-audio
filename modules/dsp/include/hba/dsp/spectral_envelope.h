// SPDX-License-Identifier: GPL-3.0-or-later
// A spectrum's shape, what Formant moves without moving the pitch: one estimate shared by the Spectral engine (from
// a frame's bins, hba/dsp/spectral_engine.h) and the Additive engine (from its partials and its noise bands).
//
// The shape is the spectrum's power density in each of the 24 Bark bands (hba/dsp/bark_bands.h), read back at any
// frequency by interpolating log level between band centres over the Bark scale. Bands as wide as the ear's
// critical bands follow a body's resonances and not its harmonics, so moving the shape moves the formants and
// leaves the partials where they are. A band with nothing in it takes its level from its neighbours.
//
// Nor is the shape hollow where a sound's partials stand further apart than a band is wide: the noise floor between
// them says nothing of the body, and a shape that dived to it would lift the partial that moves off it by the whole
// limit. So below the highest partial, a band that holds none is at least the level between those that do. Noise
// louder than that is the sound's own and shapes it, as does all noise above the partials, or with none.
//
// Use: clear(), add() each bin or noise band (its frequency and power), addPartial() each partial, finish(), then
// formantGain() per frequency. Everything is nonblocking and allocation-free; an estimate is 48 doubles.
#pragma once

#include <hba/dsp/bark_bands.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp {

// The most a formant shift raises or lowers one frequency, in dB either way.
inline constexpr double kFormantLimitDb = 24.0;

class SpectralEnvelope {
  public:
    static constexpr int kBands = kBarkCount;

    void clear() noexcept HBA_NONBLOCKING {
        for (std::size_t b = 0; b < static_cast<std::size_t>(kBands); ++b) {
            power_[b] = log_[b] = 0.0;
            partial_[b] = false;
        }
        finished_ = false;
    }

    // Adds `power` (a bin's |X|^2, or a partial's amplitude^2) at `hz`. Frequencies outside 20 Hz..20 kHz count in
    // the nearest band.
    void add(double hz, double power) noexcept HBA_NONBLOCKING {
        if (!(power > 0.0) || !std::isfinite(power) || !std::isfinite(hz))
            return;
        power_[static_cast<std::size_t>(bandOf(hz))] += power;
    }

    // Adds a partial's power, and marks its band as one that holds a partial.
    void addPartial(double hz, double power) noexcept HBA_NONBLOCKING {
        if (!(power > 0.0) || !std::isfinite(power) || !std::isfinite(hz))
            return;
        const auto band = static_cast<std::size_t>(bandOf(hz));
        power_[band] += power;
        partial_[band] = true;
    }

    // Each band's density (power per Hz) as a natural log of amplitude; hollow bands from their neighbours.
    void finish() noexcept HBA_NONBLOCKING {
        std::array<double, kBands> density;
        double loudest = 0.0;
        int top = -1; // the highest band with a partial
        for (int b = 0; b < kBands; ++b) {
            const auto i = static_cast<std::size_t>(b);
            density[i] = power_[i] / (kBarkEdgesHz[i + 1] - kBarkEdgesHz[i]);
            loudest = std::max(loudest, density[i]);
            if (partial_[i])
                top = b;
        }
        finished_ = loudest > 0.0;
        if (!finished_) {
            for (auto& l : log_)
                l = 0.0;
            return;
        }
        // An empty band would ask for an unbounded gain: fill it from the nearest bands that have power.
        const double floor = loudest * 1.0e-12;
        const auto solid = [&](int b) {
            const auto i = static_cast<std::size_t>(b);
            return density[i] > floor && (b > top || partial_[i]);
        };
        int lo = -1, hi = 0; // the nearest solid bands below and above
        for (int b = 0; b < kBands; ++b) {
            double d = density[static_cast<std::size_t>(b)];
            if (solid(b)) {
                lo = b;
            } else {
                hi = std::max(hi, b + 1);
                while (hi < kBands && !solid(hi))
                    ++hi;
                const double dl = lo >= 0 ? density[static_cast<std::size_t>(lo)] : 0.0;
                const double dh = hi < kBands ? density[static_cast<std::size_t>(hi)] : 0.0;
                d = std::max(d, lo >= 0 && hi < kBands ? std::sqrt(dl * dh) : std::max(dl, dh));
            }
            log_[static_cast<std::size_t>(b)] = 0.5 * std::log(std::max(d, floor));
        }
    }

    // The shape's amplitude at `hz` (relative: only ratios mean anything).
    double level(double hz) const noexcept HBA_NONBLOCKING { return finished_ ? std::exp(logAt(barkOf(hz))) : 1.0; }

    // The gain at `hz` that moves the shape by `ratio` (2^(semitones / 12)): what the shape was at hz / ratio over
    // what it is at hz, within kFormantLimitDb. 1 at a ratio of 1, or with nothing added.
    double formantGain(double hz, double ratio) const noexcept HBA_NONBLOCKING {
        if (!finished_ || !(ratio > 0.0) || ratio == 1.0 || !std::isfinite(hz))
            return 1.0;
        const double limit = kFormantLimitDb * (std::log(10.0) / 20.0);
        const double nepers = logAt(barkOf(hz / ratio)) - logAt(barkOf(hz));
        return std::exp(std::clamp(nepers, -limit, limit));
    }

    // Where `hz` falls on the bands, in bands from the bottom edge (0) to the top (kBands): linear in frequency
    // inside each band.
    static double barkOf(double hz) noexcept HBA_NONBLOCKING {
        if (!(hz > kBarkEdgesHz[0]))
            return 0.0;
        if (!(hz < kBarkEdgesHz[kBands]))
            return static_cast<double>(kBands);
        int b = 0;
        while (b + 1 < kBands && hz >= kBarkEdgesHz[static_cast<std::size_t>(b + 1)])
            ++b;
        const double lo = kBarkEdgesHz[static_cast<std::size_t>(b)];
        const double hi = kBarkEdgesHz[static_cast<std::size_t>(b + 1)];
        return b + (hz - lo) / (hi - lo);
    }

    static int bandOf(double hz) noexcept HBA_NONBLOCKING {
        return std::clamp(static_cast<int>(barkOf(hz)), 0, kBands - 1);
    }

    // The log level per band (natural log of amplitude density), for a picture.
    const std::array<double, kBands>& bands() const noexcept HBA_NONBLOCKING { return log_; }

  private:
    // Log level at a Bark position, linear between band centres (b + 0.5), held beyond the outer ones.
    double logAt(double bark) const noexcept HBA_NONBLOCKING {
        const double x = std::clamp(bark - 0.5, 0.0, static_cast<double>(kBands - 1));
        const auto i = static_cast<std::size_t>(std::min(static_cast<int>(x), kBands - 2));
        const double t = x - static_cast<double>(i);
        return log_[i] + t * (log_[i + 1] - log_[i]);
    }

    std::array<double, kBands> power_{};
    std::array<double, kBands> log_{};
    std::array<bool, kBands> partial_{};
    bool finished_ = false;
};

} // namespace hba::dsp
