// SPDX-License-Identifier: AGPL-3.0-or-later
// Real-time zero-allocation vocal-tract engines matching core/include/tf/vocal_tract_law.h:
//   - KellyLochbaumTube (10-section physical acoustic waveguide with closed-form DC lock)
//   - FormantCascade    (4-stage cascaded all-pole resonant low-pass vocal tube)
//   - ZPlaneCavity      (6-pole polar-morphed acoustic bass/vocal cavity)
// All audio-path calls are zero-allocation and [[clang::nonblocking]].
#pragma once

#include "tf/nonblocking.h"
#include "tf/vocal_tract_law.h"

#include <hba/dsp/control.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tf::dsp {

class KellyLochbaumTube {
  public:
    void prepare(double osRate) noexcept TF_NONBLOCKING {
        osRate_ = std::max(osRate, 1000.0);
        wallC_ = tubeOnePoleCoef(kTubeWallLpHz, osRate_);
        lipC_ = tubeOnePoleCoef(kTubeLipLpHz, osRate_);
        reset();
    }

    void reset() noexcept TF_NONBLOCKING {
        ring_.fill({});
        wallLp_.fill(0.0);
        lipState_ = 0.0;
        wp_ = 0;
    }

    void setTarget(const TubeReflections& r, double delaySamples, double wallLoss, double rLip, double invDc,
                   int steps) noexcept TF_NONBLOCKING {
        for (std::size_t i = 0; i < kTubeJunctions; ++i)
            r_[i].to(r[i], steps);
        delay_.to(std::clamp(delaySamples, 1.0, static_cast<double>(kMaxTubeSectionDelay - 2)), steps);
        wallLoss_.to(wallLoss, steps);
        rLip_.to(rLip, steps);
        invDc_.to(invDc, steps);
    }

    void snap(const TubeReflections& r, double delaySamples, double wallLoss, double rLip,
              double invDc) noexcept TF_NONBLOCKING {
        for (std::size_t i = 0; i < kTubeJunctions; ++i)
            r_[i].snap(r[i]);
        delay_.snap(std::clamp(delaySamples, 1.0, static_cast<double>(kMaxTubeSectionDelay - 2)));
        wallLoss_.snap(wallLoss);
        rLip_.snap(rLip);
        invDc_.snap(invDc);
    }

    double process(double x) noexcept TF_NONBLOCKING {
        for (auto& rv : r_)
            rv.next();
        delay_.next();
        wallLoss_.next();
        rLip_.next();
        invDc_.next();

        const double d = delay_.value;
        const int di = static_cast<int>(d);
        const double df = d - static_cast<double>(di);
        const double oneMinusDf = 1.0 - df;
        constexpr int kMask = kMaxTubeSectionDelay - 1;
        const Slice& s0 = ring_[static_cast<std::size_t>((wp_ - di) & kMask)];
        const Slice& s1 = ring_[static_cast<std::size_t>((wp_ - di - 1) & kMask)];
        const double wl = wallLoss_.value;
        const double rl = rLip_.value;

        std::array<double, kTubeSections> fArr{}, bArr{};
        for (std::size_t s = 0; s < kTubeSections; ++s) {
            const double fRaw = oneMinusDf * s0.f[s] + df * s1.f[s];
            const double bRaw = oneMinusDf * s0.b[s] + df * s1.b[s];
            wallLp_[s] += wallC_ * (fRaw - wallLp_[s]);
            fArr[s] = wl * (0.72 * fRaw + 0.28 * wallLp_[s]);
            bArr[s] = wl * bRaw;
        }

        Slice& dst = ring_[static_cast<std::size_t>(wp_)];
        dst.f[0] = x + kTubeGlottisReflection * bArr[0];
        for (std::size_t i = 0; i < kTubeJunctions; ++i) {
            const double w = r_[i].value * (fArr[i] - bArr[i + 1]);
            dst.f[i + 1] = fArr[i] + w;
            dst.b[i] = bArr[i + 1] + w;
        }
        dst.b[kTubeSections - 1] = rl * fArr[kTubeSections - 1];

        const double outRaw = (1.0 - rl) * fArr[kTubeSections - 1] * invDc_.value;
        lipState_ += lipC_ * (outRaw - lipState_);

        wp_ = (wp_ + 1) & kMask;
        return lipState_;
    }

  private:
    static_assert((kMaxTubeSectionDelay & (kMaxTubeSectionDelay - 1)) == 0, "delay length must be power of two");
    // Interleaved per-time-step layout avoids 4096-byte L1D cache-set aliasing across the 20 section rings.
    struct Slice {
        std::array<double, kTubeSections> f{};
        std::array<double, kTubeSections> b{};
    };
    double osRate_ = 192000.0;
    double wallC_ = 0.2;
    double lipC_ = 0.1;
    std::array<Slice, kMaxTubeSectionDelay> ring_{};
    std::array<double, kTubeSections> wallLp_{};
    double lipState_ = 0.0;
    int wp_ = 0;
    std::array<hba::dsp::Ramp, kTubeJunctions> r_{};
    hba::dsp::Ramp delay_{}, wallLoss_{}, rLip_{}, invDc_{};
};

class FormantCascade {
  public:
    void reset() noexcept TF_NONBLOCKING {
        for (auto& s : st_)
            s.reset();
    }

    void setTarget(const FormantCascadeTargets& t, int steps) noexcept TF_NONBLOCKING {
        for (std::size_t i = 0; i < kCascadeStages; ++i) {
            g_[i].to(t.g[i], steps);
            k_[i].to(t.k[i], steps);
        }
        gain_.to(t.gain, steps);
    }

    void snap(const FormantCascadeTargets& t) noexcept TF_NONBLOCKING {
        for (std::size_t i = 0; i < kCascadeStages; ++i) {
            g_[i].snap(t.g[i]);
            k_[i].snap(t.k[i]);
        }
        gain_.snap(t.gain);
    }

    double process(double x) noexcept TF_NONBLOCKING {
        gain_.next();
        double y = x;
        for (std::size_t i = 0; i < kCascadeStages; ++i) {
            g_[i].next();
            k_[i].next();
            const auto c = hba::dsp::SvfCoefs::fromGK(g_[i].value, k_[i].value);
            y = st_[i].lowpass(c, y);
        }
        return gain_.value * y;
    }

  private:
    std::array<hba::dsp::SvfState, kCascadeStages> st_{};
    std::array<hba::dsp::Ramp, kCascadeStages> g_{}, k_{};
    hba::dsp::Ramp gain_{};
};

class ZPlaneCavity {
  public:
    void reset() noexcept TF_NONBLOCKING {
        for (auto& s : st_)
            s.reset();
    }

    void setTarget(const CavityTargets& t, int steps) noexcept TF_NONBLOCKING {
        for (std::size_t i = 0; i < kCavityStages; ++i) {
            g_[i].to(t.g[i], steps);
            k_[i].to(t.k[i], steps);
        }
        bellMix_[0].to(t.bellMix[0], steps);
        bellMix_[1].to(t.bellMix[1], steps);
        gain_.to(t.gain, steps);
    }

    void snap(const CavityTargets& t) noexcept TF_NONBLOCKING {
        for (std::size_t i = 0; i < kCavityStages; ++i) {
            g_[i].snap(t.g[i]);
            k_[i].snap(t.k[i]);
        }
        bellMix_[0].snap(t.bellMix[0]);
        bellMix_[1].snap(t.bellMix[1]);
        gain_.snap(t.gain);
    }

    double process(double x) noexcept TF_NONBLOCKING {
        gain_.next();
        double y = x;
        for (std::size_t i = 0; i < 2; ++i) {
            g_[i].next();
            k_[i].next();
            bellMix_[i].next();
            const auto c = hba::dsp::SvfCoefs::fromGK(g_[i].value, k_[i].value);
            const double bp = st_[i].bandpass(c, y);
            y += bellMix_[i].value * bp;
        }
        g_[2].next();
        k_[2].next();
        const auto cLp = hba::dsp::SvfCoefs::fromGK(g_[2].value, k_[2].value);
        y = st_[2].lowpass(cLp, y);
        return gain_.value * y;
    }

  private:
    std::array<hba::dsp::SvfState, kCavityStages> st_{};
    std::array<hba::dsp::Ramp, kCavityStages> g_{}, k_{};
    std::array<hba::dsp::Ramp, 2> bellMix_{};
    hba::dsp::Ramp gain_{};
};

// One audio channel's complete 3-mode physical/acoustic vocal tract with click-free mode crossfading.
class VocalTractChannel {
  public:
    void prepare(double osRate) noexcept TF_NONBLOCKING {
        osRate_ = std::max(osRate, 1000.0);
        tube_.prepare(osRate_);
        reset();
    }

    void reset() noexcept TF_NONBLOCKING {
        tube_.reset();
        cascade_.reset();
        cavity_.reset();
    }

    void resetMode(VocalTractMode mode) noexcept TF_NONBLOCKING {
        switch (mode) {
        case VocalTractMode::tube:
            tube_.reset();
            break;
        case VocalTractMode::formant:
            cascade_.reset();
            break;
        case VocalTractMode::cavity:
            cavity_.reset();
            break;
        }
    }

    struct TubeShared {
        TubeReflections r{};
        double wallLoss = 0.99;
        double rLip = -0.7;
        double invDc = 1.0;
    };

    static TubeShared computeTubeShared(double x, double y, double focus, int vowelA = 5,
                                        int vowelB = 2) noexcept TF_NONBLOCKING {
        TubeShared s{};
        s.r = tubeReflections(tubeAreasAt(x, y, vowelA, vowelB));
        s.wallLoss = tubeWallLoss(focus);
        s.rLip = tubeLipReflection(focus);
        s.invDc = 1.0 / std::max(std::abs(klDcGain(s.r, s.wallLoss, kTubeGlottisReflection, s.rLip)), 1.0e-4);
        return s;
    }

    void updateTube(const TubeShared& s, double sizeSemitones, int steps, bool snap) noexcept TF_NONBLOCKING {
        const double delay = tubeSectionDelaySamples(sizeSemitones, osRate_);
        if (snap)
            tube_.snap(s.r, delay, s.wallLoss, s.rLip, s.invDc);
        else
            tube_.setTarget(s.r, delay, s.wallLoss, s.rLip, s.invDc, steps);
    }

    void update(VocalTractMode from, VocalTractMode to, double x, double y, double sizeSemitones, double focus,
                int steps, bool snap, int vowelA = 5, int vowelB = 2,
                const TubeShared* precomputedTube = nullptr) noexcept TF_NONBLOCKING {
        const auto apply = [&](VocalTractMode m) noexcept TF_NONBLOCKING {
            if (m == VocalTractMode::tube) {
                if (precomputedTube != nullptr) {
                    updateTube(*precomputedTube, sizeSemitones, steps, snap);
                } else {
                    const TubeShared s = computeTubeShared(x, y, focus, vowelA, vowelB);
                    updateTube(s, sizeSemitones, steps, snap);
                }
            } else if (m == VocalTractMode::formant) {
                const auto t = formantCascadeTargets(x, y, sizeSemitones, focus, osRate_, vowelA, vowelB);
                if (snap)
                    cascade_.snap(t);
                else
                    cascade_.setTarget(t, steps);
            } else {
                const auto c = cavityTargets(x, y, sizeSemitones, focus, osRate_, vowelA, vowelB);
                if (snap)
                    cavity_.snap(c);
                else
                    cavity_.setTarget(c, steps);
            }
        };
        apply(to);
        if (from != to)
            apply(from);
    }

    double runMode(VocalTractMode m, double x) noexcept TF_NONBLOCKING {
        switch (m) {
        case VocalTractMode::tube:
            return tube_.process(x);
        case VocalTractMode::formant:
            return cascade_.process(x);
        case VocalTractMode::cavity:
            return cavity_.process(x);
        }
        return x;
    }

    double process(VocalTractMode from, VocalTractMode to, double modeMix, double amount,
                   double x) noexcept TF_NONBLOCKING {
        if (amount <= 1.0e-5)
            return x;
        double wet = runMode(to, x);
        if (modeMix < 1.0 && from != to) {
            const double old = runMode(from, x);
            wet = modeMix * wet + (1.0 - modeMix) * old;
        }
        return (1.0 - amount) * x + amount * wet;
    }

  private:
    double osRate_ = 192000.0;
    KellyLochbaumTube tube_{};
    FormantCascade cascade_{};
    ZPlaneCavity cavity_{};
};

} // namespace tf::dsp
