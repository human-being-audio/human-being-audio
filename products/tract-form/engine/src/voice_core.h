// SPDX-License-Identifier: AGPL-3.0-or-later
// The reese voices' oscillator models and the dual filters at Reach and Filter 2.
//
// Models, each phase-modulated by the master, feedback and Cross-FM:
//   Sine    a pure sine with the warped sine sin(phi + 0.85 shape sin phi) blended in
//   Saw     a PolyBLEP saw whose ramp Shape bends by the same warp
//   Pulse   a PolyBLEP pulse, width 0.5 down to 0.05 with Shape, DC removed
//   PD      Casio-style resonant phase distortion: (1 - t)(1 - cos 2 pi k t),
//           k = 2^(4 shape), restarted every cycle, so it stays harmonic
//   Hyper   Seven-saw asymmetric detuned stack, detune and side mix driven by Shape
//   FS All  All-harmonic formant-shaping FM (C^2 von Mises skirt packet + fundamental)
//   FS Odd  Odd-harmonic half-wave antisymmetric formant packet
//   FS Res  Dual-formant resonant FM carrier (coupled F1/F2 vocal packets)
// The filters run at the oversampled rate. Clean is a 24 dB/oct Butterworth; models 6..15 and all
// Filter 2 models delegate to hba::dsp::Filter so pictures and playback share one exact law.
#pragma once

#include "harmonic.h"

#include "tf/filter_law.h"
#include "tf/nonblocking.h"
#include "tf/params.h"
#include "tf/voice_law.h"

#include <hba/dsp/control.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/oscillator.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/va_filter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace tf::dsp {

using tf::kHyperDetune;
using tf::kWarpDepth;
using tf::modelSample;
using tf::ModelShape;
using tf::modelShape;
using tf::warpedSine;

// Continuous 7-saw stack for the voice's centre oscillator: six genuinely detuned
// PolyBLEP side saws summed around the centre saw, all receiving master PM + feedback + Cross-FM.
inline double hyperCenterSample(std::array<double, 6>& sidePhases, const ModelShape& m, double tCenter, double dtCenter,
                                double inc, double modCycles, double offset) noexcept TF_NONBLOCKING {
    const double stepCenter = std::min(std::abs(dtCenter), 0.5);
    const double center = (2.0 * tCenter - 1.0) - hba::dsp::polyBlep(tCenter, stepCenter);
    const double dMod = dtCenter - inc;
    double sides = 0.0;
    for (std::size_t k = 0; k < 6; ++k) {
        const double sInc = inc * (1.0 + m.hyperDetune * kHyperDetune[k]);
        sidePhases[k] += sInc;
        sidePhases[k] -= std::floor(sidePhases[k]);
        const double tk = hba::dsp::frac(sidePhases[k] + offset + modCycles);
        const double sk = std::clamp(std::abs(sInc + dMod), 1.0e-6, 0.45);
        sides += (2.0 * tk - 1.0) - hba::dsp::polyBlep(tk, sk);
    }
    const double sideGain = m.hyperSide / 2.6;
    const double norm = 1.0 / std::sqrt(1.0 + 6.0 * sideGain * sideGain);
    return (center + sideGain * sides) * norm;
}

// Per-sample filter controls for Filter A (Reach).
struct FilterControls {
    double cutoffHz = 1000.0;
    double g = 0.0;
    double res = 0.0;
    double drive = 1.0;
    ReachCoefs clean{};
    hba::dsp::SvfCoefs svf{};
    hba::dsp::FilterCoefs sharedFrom{};
    hba::dsp::FilterCoefs sharedTo{};
};

inline bool usesSvf(FilterType t) noexcept TF_NONBLOCKING { return t == FilterType::lowpass || t == FilterType::notch; }

// Updates `c` in place so its cached shared FilterCoefs skip trig recomputation when nothing moved.
inline void updateFilterControls(FilterControls& c, double cutoffHz, double g, double res, double drive,
                                 FilterType from, FilterType to,
                                 const hba::dsp::FilterRate& rate) noexcept TF_NONBLOCKING {
    c.cutoffHz = cutoffHz;
    c.g = g;
    c.res = res;
    c.drive = drive;
    if (from == FilterType::clean || to == FilterType::clean)
        c.clean = reachCoefs(g);
    if (usesSvf(from) || usesSvf(to))
        c.svf = hba::dsp::SvfCoefs::fromGK(g, svfDamping(res));
    if (isSharedFilter(to))
        c.sharedTo.set({filterTypeToSharedModel(to), cutoffHz, res, 0.5, true}, rate);
    if (from != to && isSharedFilter(from))
        c.sharedFrom.set({filterTypeToSharedModel(from), cutoffHz, res, 0.5, true}, rate);
}

// The controls for one sample, with only the coefficients the playing types use.
inline FilterControls filterControls(double cutoffHz, double g, double res, double drive, FilterType from,
                                     FilterType to, const hba::dsp::FilterRate& rate) noexcept TF_NONBLOCKING {
    FilterControls c{};
    updateFilterControls(c, cutoffHz, g, res, drive, from, to, rate);
    return c;
}

// One channel's Filter A, holding every type's state so a type change crossfades cleanly.
class VoiceFilter {
  public:
    void prepare(double osRate) {
        shared_[0].prepare(osRate);
        shared_[1].prepare(osRate);
    }

    void reset(std::uint32_t seed = 0x23456789u) noexcept TF_NONBLOCKING {
        clean_.reset();
        ladder_.reset();
        postPole1_.reset();
        korg_.reset();
        lowpass_.reset();
        notch_.reset();
        shared_[0].reset(seed);
        shared_[1].reset(seed ^ 0x9e3779b9u);
    }

    void swapSharedSlots() noexcept TF_NONBLOCKING { sharedSlot_ ^= 1; }

    void resetType(FilterType type, bool flipSharedSlot = true) noexcept TF_NONBLOCKING {
        switch (type) {
        case FilterType::clean:
            clean_.reset();
            break;
        case FilterType::ladder:
            ladder_.reset();
            break;
        case FilterType::ms20:
            korg_.reset();
            break;
        case FilterType::lowpass:
            lowpass_.reset();
            break;
        case FilterType::notch:
            notch_.reset();
            break;
        case FilterType::postPole1:
            postPole1_.reset();
            break;
        default:
            if (flipSharedSlot)
                sharedSlot_ ^= 1;
            shared_[static_cast<std::size_t>(sharedSlot_)].reset();
            break;
        }
    }

    double run(FilterType type, bool isTo, bool toIsShared, const FilterControls& c, double x,
               double stereoSign = 0.0) noexcept TF_NONBLOCKING {
        switch (type) {
        case FilterType::clean:
            return clean_.process(c.clean, x);
        case FilterType::ladder: {
            const double k = ladderFeedback(c.res);
            return ladderMakeup(k) * ladder_.process(x, c.g, k, c.drive);
        }
        case FilterType::ms20:
            return korg_.process(x, c.g, korg35Feedback(c.res), c.drive);
        case FilterType::lowpass:
            return lowpass_.lowpass(c.svf, hba::dsp::softSaturate(c.drive * x, kSvfLimit));
        case FilterType::notch: {
            const double in = hba::dsp::softSaturate(c.drive * x, kSvfLimit);
            double band = 0.0, low = 0.0;
            notch_.tick(c.svf, in, band, low);
            return in - c.svf.k * band;
        }
        case FilterType::postPole1:
            return postPole1_.process(x, c.g, c.res, 4, true, c.drive);
        default: {
            const double in = hba::dsp::softSaturate(c.drive * x, kSvfLimit);
            // When crossfading from a shared model to a built-in model, sharedSlot_ was not flipped
            // so the live fading-out shared state still lives in sharedSlot_ (not sharedSlot_ ^ 1).
            const auto slot =
                static_cast<std::size_t>(isTo ? sharedSlot_ : (toIsShared ? (sharedSlot_ ^ 1) : sharedSlot_));
            return shared_[slot].process(isTo ? c.sharedTo : c.sharedFrom, in, stereoSign);
        }
        }
    }

    // `mix` runs 0 -> 1 across a type change from `from` to `to`.
    double process(FilterType from, FilterType to, double mix, const FilterControls& c, double x,
                   double stereoSign = 0.0) noexcept TF_NONBLOCKING {
        if (to == FilterType::clean && (mix >= 1.0 || from == to))
            return clean_.process(c.clean, x);
        const bool toIsShared = isSharedFilter(to);
        const double now = run(to, true, toIsShared, c, x, stereoSign);
        if (mix >= 1.0 || from == to)
            return now;
        return mix * now + (1.0 - mix) * run(from, false, toIsShared, c, x, stereoSign);
    }

  private:
    static constexpr double kSvfLimit = 1.5;
    ReachFilter clean_;
    hba::dsp::TptLadder ladder_;
    hba::dsp::TptPostPole1Ladder postPole1_;
    hba::dsp::TptKorg35 korg_;
    hba::dsp::SvfState lowpass_, notch_;
    std::array<hba::dsp::Filter, 2> shared_{};
    int sharedSlot_ = 0;
};

// One channel's Filter B (dual-filter second stage), backed by two hba::dsp::Filter slots for click-free swaps.
class Filter2Channel {
  public:
    void prepare(double osRate) {
        slots_[0].prepare(osRate);
        slots_[1].prepare(osRate);
    }

    void reset(std::uint32_t seed = 0x3456789au) noexcept TF_NONBLOCKING {
        slots_[0].reset(seed);
        slots_[1].reset(seed ^ 0x7f4a7c15u);
    }

    void swapSlots() noexcept TF_NONBLOCKING { slot_ ^= 1; }

    void resetTarget(bool flipSlot = true) noexcept TF_NONBLOCKING {
        if (flipSlot)
            slot_ ^= 1;
        slots_[static_cast<std::size_t>(slot_)].reset();
    }

    double process(Filter2Type from, Filter2Type to, double mix, const hba::dsp::FilterCoefs& cFrom,
                   const hba::dsp::FilterCoefs& cTo, double x, double stereoSign = 0.0) noexcept TF_NONBLOCKING {
        const double now =
            to == Filter2Type::off ? x : slots_[static_cast<std::size_t>(slot_)].process(cTo, x, stereoSign);
        if (mix >= 1.0 || from == to)
            return now;
        const double old =
            from == Filter2Type::off ? x : slots_[static_cast<std::size_t>(slot_ ^ 1)].process(cFrom, x, stereoSign);
        return mix * now + (1.0 - mix) * old;
    }

  private:
    std::array<hba::dsp::Filter, 2> slots_{};
    int slot_ = 0;
};

// Stage-2 asymmetric warm tube saturation for Inter-Fold routing (peak-normalized headroom, DC-blocked).
class Stage2Tube {
  public:
    void prepare(double osRate) noexcept TF_NONBLOCKING {
        dcCoef_ = 1.0 - std::exp(-hba::dsp::kTwoPi * 4.5 / std::max(osRate, 1000.0));
        tanhBias_ = std::tanh(kBias);
        lastAmount_ = -1.0;
        dc_ = 0.0;
    }
    void reset() noexcept TF_NONBLOCKING { dc_ = 0.0; }
    double process(double x, double amount) noexcept TF_NONBLOCKING {
        if (amount <= 1.0e-5) {
            dc_ = 0.0;
            return x;
        }
        // Asymmetric soft saturation normalized to its full-scale span so headroom holds near unity
        // across drive settings instead of collapsing by 1/g.
        if (amount != lastAmount_) {
            lastAmount_ = amount;
            g_ = 1.0 + 1.8 * amount;
            const double peakSpan = 0.5 * (std::tanh(g_ + kBias) - std::tanh(-g_ + kBias));
            invPeakScale_ = 0.90 / std::max(peakSpan, 1.0e-6);
        }
        const double sat = (std::tanh(g_ * x + kBias) - tanhBias_) * invPeakScale_;
        dc_ += dcCoef_ * (sat - dc_);
        const double wet = sat - dc_;
        return (1.0 - amount) * x + amount * wet;
    }

  private:
    static constexpr double kBias = 0.24;
    double dcCoef_ = 1.5e-4;
    double dc_ = 0.0;
    double tanhBias_ = 0.23549574953849794; // std::tanh(kBias)
    double lastAmount_ = -1.0;
    double g_ = 1.0;
    double invPeakScale_ = 0.90;
};

} // namespace tf::dsp
