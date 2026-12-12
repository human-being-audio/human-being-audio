// SPDX-License-Identifier: AGPL-3.0-or-later
// Real-time zero-allocation vocal-tract engines matching core/include/tf/vocal_tract_law.h:
//   - KellyLochbaumTube (10-section physical acoustic waveguide with closed-form DC lock)
//   - FormantCascade    (4-stage cascaded all-pole resonant low-pass vocal tube)
//   - ZPlaneCavity      (6-pole polar-morphed acoustic bass/vocal cavity)
// All audio-path calls are zero-allocation and [[clang::nonblocking]].
#pragma once

#include "ramp_bank.h"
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
        for (auto& b : fwd_)
            for (auto& x : b)
                x = 0.0;
        for (auto& b : bwd_)
            for (auto& x : b)
                x = 0.0;
        for (auto& x : wallLp_)
            x = 0.0;
        lipState_ = 0.0;
        wp_ = 0;
    }

    void setTarget(const TubeReflections& r, double delaySamples, double wallLoss, double rLip, double invDc,
                   int steps) noexcept TF_NONBLOCKING {
        ramps_.to(controls(r, delaySamples, wallLoss, rLip, invDc), steps);
    }

    void snap(const TubeReflections& r, double delaySamples, double wallLoss, double rLip,
              double invDc) noexcept TF_NONBLOCKING {
        ramps_.snap(controls(r, delaySamples, wallLoss, rLip, invDc));
    }

    double process(double x) noexcept TF_NONBLOCKING {
        ramps_.next();
        const auto& v = ramps_.value;

        const double d = v[kDelay];
        const int di = static_cast<int>(d);
        const double df = d - static_cast<double>(di);
        constexpr int kMask = kMaxTubeSectionDelay - 1;
        const auto idx0 = static_cast<std::size_t>((wp_ - di) & kMask);
        const auto idx1 = static_cast<std::size_t>((wp_ - di - 1) & kMask);
        const double wl = v[kWallLoss];
        const double rl = v[kRLip];

        std::array<double, kTubeSections> fArr{}, bArr{};
        for (std::size_t s = 0; s < kTubeSections; ++s) {
            const double fRaw = (1.0 - df) * fwd_[idx0][s] + df * fwd_[idx1][s];
            const double bRaw = (1.0 - df) * bwd_[idx0][s] + df * bwd_[idx1][s];
            wallLp_[s] += wallC_ * (fRaw - wallLp_[s]);
            fArr[s] = wl * (0.72 * fRaw + 0.28 * wallLp_[s]);
            bArr[s] = wl * bRaw;
        }

        std::array<double, kTubeSections> fNext{}, bNext{};
        fNext[0] = x + kTubeGlottisReflection * bArr[0];
        for (std::size_t i = 0; i < kTubeJunctions; ++i) {
            const double w = v[i] * (fArr[i] - bArr[i + 1]);
            fNext[i + 1] = fArr[i] + w;
            bNext[i] = bArr[i + 1] + w;
        }
        bNext[kTubeSections - 1] = rl * fArr[kTubeSections - 1];

        const double outRaw = (1.0 - rl) * fArr[kTubeSections - 1] * v[kInvDc];
        lipState_ += lipC_ * (outRaw - lipState_);

        const auto wIdx = static_cast<std::size_t>(wp_);
        fwd_[wIdx] = fNext;
        bwd_[wIdx] = bNext;
        wp_ = (wp_ + 1) & kMask;
        return lipState_;
    }

  private:
    static_assert((kMaxTubeSectionDelay & (kMaxTubeSectionDelay - 1)) == 0, "delay length must be power of two");
    // The junctions' reflections, then the section delay, wall loss, lip reflection and DC compensation.
    static constexpr std::size_t kDelay = kTubeJunctions;
    static constexpr std::size_t kWallLoss = kDelay + 1;
    static constexpr std::size_t kRLip = kDelay + 2;
    static constexpr std::size_t kInvDc = kDelay + 3;
    using Controls = std::array<double, kInvDc + 1>;
    static Controls controls(const TubeReflections& r, double delaySamples, double wallLoss, double rLip,
                             double invDc) noexcept TF_NONBLOCKING {
        Controls c{};
        for (std::size_t i = 0; i < kTubeJunctions; ++i)
            c[i] = r[i];
        c[kDelay] = std::clamp(delaySamples, 1.0, static_cast<double>(kMaxTubeSectionDelay - 2));
        c[kWallLoss] = wallLoss;
        c[kRLip] = rLip;
        c[kInvDc] = invDc;
        return c;
    }
    double osRate_ = 192000.0;
    double wallC_ = 0.2;
    double lipC_ = 0.1;
    // Every junction reads the same two instants. Keep all sections at each instant contiguous.
    std::array<std::array<double, kTubeSections>, kMaxTubeSectionDelay> fwd_{};
    std::array<std::array<double, kTubeSections>, kMaxTubeSectionDelay> bwd_{};
    std::array<double, kTubeSections> wallLp_{};
    double lipState_ = 0.0;
    int wp_ = 0;
    RampBank<kInvDc + 1> ramps_{};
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

// Precomputed control-rate vocal tract coefficients shared across Pre/Post pairs.
struct VocalTractTargets {
    TubeReflections tubeR{};
    double tubeDelay = 1.0;
    double tubeWallLoss = 0.99;
    double tubeRLip = -0.8;
    double tubeInvDc = 1.0;
    FormantCascadeTargets cascade{};
    CavityTargets cavity{};

    static VocalTractTargets compute(VocalTractMode mode, double x, double y, double sizeSemitones, double focus,
                                     double osRate, int vowelA = 5, int vowelB = 2) noexcept TF_NONBLOCKING {
        VocalTractTargets out{};
        if (mode == VocalTractMode::tube) {
            out.tubeR = tubeReflections(tubeAreasAt(x, y, vowelA, vowelB));
            out.tubeDelay = tubeSectionDelaySamples(sizeSemitones, osRate);
            out.tubeWallLoss = tf::tubeWallLoss(focus);
            out.tubeRLip = tubeLipReflection(focus);
            out.tubeInvDc =
                1.0 /
                std::max(std::abs(klDcGain(out.tubeR, out.tubeWallLoss, kTubeGlottisReflection, out.tubeRLip)), 1.0e-4);
        } else if (mode == VocalTractMode::formant) {
            out.cascade = formantCascadeTargets(x, y, sizeSemitones, focus, osRate, vowelA, vowelB);
        } else {
            out.cavity = cavityTargets(x, y, sizeSemitones, focus, osRate, vowelA, vowelB);
        }
        return out;
    }
};

inline std::array<VocalTractTargets, 2> stereoTractTargets(VocalTractMode mode, double x, double y, double sizeSt,
                                                           double stereoSt, double focus, double osRate, int vowelA,
                                                           int vowelB) noexcept TF_NONBLOCKING {
    const auto a = VocalTractTargets::compute(mode, x, y, sizeSt + stereoSt, focus, osRate, vowelA, vowelB);
    if (stereoSt == 0.0)
        return {a, a};
    if (mode == VocalTractMode::tube) {
        // Width changes tube length alone. The cross sections and their DC compensation follow the same pad.
        auto b = a;
        b.tubeDelay = tubeSectionDelaySamples(sizeSt - stereoSt, osRate);
        return {a, b};
    }
    return {a, VocalTractTargets::compute(mode, x, y, sizeSt - stereoSt, focus, osRate, vowelA, vowelB)};
}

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

    void applyTargets(VocalTractMode mode, const VocalTractTargets& t, int steps, bool snap) noexcept TF_NONBLOCKING {
        if (mode == VocalTractMode::tube) {
            if (snap)
                tube_.snap(t.tubeR, t.tubeDelay, t.tubeWallLoss, t.tubeRLip, t.tubeInvDc);
            else
                tube_.setTarget(t.tubeR, t.tubeDelay, t.tubeWallLoss, t.tubeRLip, t.tubeInvDc, steps);
        } else if (mode == VocalTractMode::formant) {
            if (snap)
                cascade_.snap(t.cascade);
            else
                cascade_.setTarget(t.cascade, steps);
        } else {
            if (snap)
                cavity_.snap(t.cavity);
            else
                cavity_.setTarget(t.cavity, steps);
        }
    }

    void update(VocalTractMode from, VocalTractMode to, double x, double y, double sizeSemitones, double focus,
                int steps, bool snap, int vowelA = 5, int vowelB = 2) noexcept TF_NONBLOCKING {
        const auto apply = [&](VocalTractMode m) noexcept TF_NONBLOCKING {
            applyTargets(m, VocalTractTargets::compute(m, x, y, sizeSemitones, focus, osRate_, vowelA, vowelB), steps,
                         snap);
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
