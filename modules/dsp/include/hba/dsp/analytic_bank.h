// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp {

// sin(hθ + φ) = sin(hθ) cos(φ) + cos(hθ) sin(φ). Keeping both quadratures lets a caller
// rotate an entire band of harmonics at one speed without shifting the carrier or its pitch.
struct Quadrature {
    float sine = 0;
    float cosine = 0;

    Quadrature towards(Quadrature other, float t) const noexcept HBA_NONBLOCKING {
        return {sine + t * (other.sine - sine), cosine + t * (other.cosine - cosine)};
    }
};

// Resolve the morph once per output sample, shared across harmonic bands and oversampled reads.
template <int Frames> class AnalyticFrame {
    static_assert(Frames >= 2);
    std::size_t index_;
    float blend_;

  public:
    explicit AnalyticFrame(double shape) noexcept HBA_NONBLOCKING {
        const double pos = std::clamp(shape, 0.0, 1.0) * (Frames - 1);
        index_ = std::min<std::size_t>(Frames - 2, static_cast<std::size_t>(pos));
        blend_ = static_cast<float>(pos - static_cast<double>(index_));
    }
    std::size_t index() const noexcept HBA_NONBLOCKING { return index_; }
    float blend() const noexcept HBA_NONBLOCKING { return blend_; }
};

// A row holds one spectrum as cumulative bands from First to each of the Limits. The reader
// fades out the top octave in steps at those cutoffs as a note goes up. Nothing is switched
// hard at a mip boundary. Populate once off the audio thread and share across all voices.
template <int Frames, int Resolution, int First, int... Limits> class AnalyticBank {
    static constexpr std::array<int, sizeof...(Limits)> tops{Limits...};
    static_assert(Frames >= 2 && First >= 1 && !tops.empty());
    static_assert(tops.front() >= First && 2 * tops.back() < Resolution);
    static_assert(
        [] {
            for (std::size_t i = 1; i < tops.size(); ++i)
                if (tops[i - 1] >= tops[i])
                    return false;
            return true;
        }(),
        "AnalyticBank requires strictly increasing harmonic limits");

    using Cycle = std::array<Quadrature, Resolution + 1>;
    std::array<std::array<Cycle, Frames>, tops.size()> tables_{};

    static constexpr int fadeEnd(std::size_t mip) noexcept {
        return mip + 1 == tops.size() ? tops[mip] + 1 : tops[mip + 1];
    }

  public:
    // This is the exact coefficient of one harmonic across the reader's mip fade.
    static double weight(int harmonic, double limit) noexcept HBA_NONBLOCKING {
        if (harmonic < First || harmonic > tops.back())
            return 0;
        if (limit >= tops.back() + 1.0)
            return 1;
        if (harmonic >= limit)
            return 0;
        std::size_t m = 0;
        while (tops[m] < harmonic)
            ++m;
        return std::clamp((limit - tops[m]) / (fadeEnd(m) - tops[m]), 0.0, 1.0);
    }

    template <class Gain> void prepare(Gain gain) {
        std::array<Quadrature, Resolution> unit{};
        for (std::size_t i = 0; i < unit.size(); ++i) {
            const double a = kTwoPi * static_cast<double>(i) / Resolution;
            unit[i] = {static_cast<float>(std::sin(a)), static_cast<float>(std::cos(a))};
        }
        for (std::size_t frame = 0; frame < Frames; ++frame) {
            int harmonic = First;
            for (std::size_t m = 0; m < tops.size(); ++m) {
                auto& cycle = tables_[m][frame];
                if (m == 0)
                    cycle.fill({});
                else
                    cycle = tables_[m - 1][frame];
                for (; harmonic <= tops[m]; ++harmonic) {
                    const float g = static_cast<float>(gain(static_cast<int>(frame), harmonic));
                    if (g == 0)
                        continue;
                    for (std::size_t i = 0; i < Resolution; ++i) {
                        const auto& p = unit[(i * static_cast<std::size_t>(harmonic)) % Resolution];
                        cycle[i].sine += g * p.sine;
                        cycle[i].cosine += g * p.cosine;
                    }
                }
                cycle[Resolution] = cycle[0];
            }
        }
    }

    // Resolve a harmonic limit once for all phases and oversamples at this pitch.
    class Band {
        friend class AnalyticBank;
        std::size_t mip;
        float fade;
        Band(std::size_t m, float f) noexcept HBA_NONBLOCKING : mip(m), fade(f) {}

      public:
        bool active() const noexcept HBA_NONBLOCKING { return mip != 0 || fade != 0.f; }
    };

    static Band select(double limit) noexcept HBA_NONBLOCKING {
        if (limit >= tops.back() + 1.0)
            return {tops.size(), 0.f};
        if (limit <= tops.front())
            return {0, 0.f};
        auto mip = tops.size() - 1;
        while (mip != 0 && limit <= tops[mip])
            --mip;
        return {mip, static_cast<float>((limit - tops[mip]) / (fadeEnd(mip) - tops[mip]))};
    }

    // A finite phase in turns, normalized frame position and highest allowed harmonic
    // (e.g. 0.48 * sampleRate / fundamental). Use the same budget on both sides of a pair.
    Quadrature read(double phase, double shape, double limit) const noexcept HBA_NONBLOCKING {
        return read(phase, AnalyticFrame<Frames>{shape}, select(limit));
    }

    Quadrature read(double phase, AnalyticFrame<Frames> frame, double limit) const noexcept HBA_NONBLOCKING {
        return read(phase, frame, select(limit));
    }

    Quadrature read(double phase, AnalyticFrame<Frames> frame, Band band) const noexcept HBA_NONBLOCKING {
        if (!band.active())
            return {};
        const double x = frac(phase) * Resolution;
        const auto i = std::min<std::size_t>(static_cast<std::size_t>(x), Resolution - 1);
        const float t = static_cast<float>(x - static_cast<double>(i));
        const auto f = frame.index();
        const float blend = frame.blend();
        auto at = [&](std::size_t mip) noexcept HBA_NONBLOCKING {
            const auto& a = tables_[mip][f];
            const auto& b = tables_[mip][f + 1];
            return a[i].towards(a[i + 1], t).towards(b[i].towards(b[i + 1], t), blend);
        };
        if (band.mip == tops.size())
            return at(tops.size() - 1);
        const auto lower = band.mip == 0 ? Quadrature{} : at(band.mip - 1);
        return lower.towards(at(band.mip), band.fade);
    }
};
} // namespace hba::dsp
