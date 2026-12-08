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

// The Sine model: a pure PM sine blended with the
// warped sine sin(rad + k sin rad), the warp eased off near Nyquist. Under Beat
// lock it warps against the locked phase so every harmonic beats at one rate.
inline double warpedSine(double shp, double phi, double phiLock, double mod, double inc,
                         bool locked) noexcept TF_NONBLOCKING {
    const double rad = phi + mod;
    const double s1 = std::sin(rad);
    if (shp <= 1.0e-5)
        return s1;
    const double nyqGuard = std::clamp((0.36 - 4.0 * inc) / 0.10, 0.0, 1.0);
    if (locked) {
        const double warp = 0.88 * shp * nyqGuard;
        return std::sin(phi + warp * std::sin(phiLock) + mod);
    }
    const double warp = 0.85 * shp * nyqGuard;
    const double rich = std::sin(rad + warp * s1);
    return (1.0 - shp) * s1 + shp * rich;
}

inline constexpr double kWarpDepth = 0.85; // Saw's bend at Shape 1: the Sine model's warp depth
inline constexpr double kPdMaxOctaves = 4.0;
// Asymmetric detune ratios for the six side saws (Szabo).
inline constexpr std::array<double, 6> kHyperDetune{-0.11002313, -0.06288439, -0.01952356,
                                                    0.01991221,  0.06216538,  0.10745242};

// Model-dependent constants, recomputed per control period.
struct ModelShape {
    double bend = 0.0;         // Saw: warp depth
    double width = 0.5;        // Pulse: duty cycle
    double pulseDc = 0.0;      // Pulse: mean of the raw wave
    double pdK = 1.0;          // PD: resonance harmonic
    double pdDc = 0.5;         // PD: mean of the raw wave
    double hyperDetune = 0.06; // Hyper: detune span (~+/-4..36 ct)
    double hyperSide = 0.55;   // Hyper: side-saw mix gain
    double glottalOq = 0.62;   // Glottal: open quotient O_q in [0.34, 0.86]
    double glottalDc = 0.62 / hba::dsp::kPi;
    double glottalNorm = 2.0;
    double triFold = 0.0; // Tri: smooth sinusoidal warm fold amount
    double fsK = 2.5;     // Formant: centre harmonic
    double fsSkirt = 1.4; // Formant: von Mises skirt exponent
    double fsNorm = 1.3;  // Formant: RMS-matched packet gain
    double fsMaxK = 32.0; // smooth control-rate Nyquist ceiling for Formant-FM harmonic index
};

inline ModelShape modelShape(double shape, double peakInc = 1.0e-3) noexcept TF_NONBLOCKING {
    const double s = std::clamp(shape, 0.0, 1.0);
    ModelShape m;
    m.bend = kWarpDepth * s;
    m.width = 0.5 - 0.42 * s;
    m.pulseDc = 2.0 * m.width - 1.0;
    m.pdK = std::exp2(3.0 * s); // gentler 1..8 harmonic range for musical warmth
    const double w = hba::dsp::kTwoPi * m.pdK;
    m.pdDc = 0.5 - (1.0 - std::cos(w)) / (w * w);

    // Hyper: lush quadratic detune from velvety +/-4 ct chorus-saw up to wide +/-36 ct rolling Reese.
    m.hyperDetune = 0.025 + 0.185 * (0.35 * s + 0.65 * s * s);
    m.hyperSide = 0.38 + 0.46 * s;

    // Physical Glottal pulse: s = 0 -> mellow baritone/cello (Oq = 0.86), s = 1 -> rich vocal brass (Oq = 0.34).
    m.glottalOq = 0.86 - 0.52 * s;
    m.glottalDc = m.glottalOq / hba::dsp::kPi;
    m.glottalNorm = 1.68 / std::sqrt(m.glottalOq);

    m.triFold = s;

    // Smooth Formant-FM carrier (warm tilted harmonic packet, zero harsh fizz).
    m.fsK = 1.6 * std::exp2(2.8 * s);
    m.fsSkirt = 0.85 + 2.8 * s;
    m.fsNorm = 1.25 * std::sqrt(1.0 + 0.45 * m.fsSkirt);
    m.fsMaxK = std::clamp(0.32 / std::max(peakInc, 1.0e-5), 1.0, 32.0);
    return m;
}

// One sample of a non-sine model. `t` is the phase in cycles, [0, 1), and `dt`
// how far it moved this sample (cycles, either direction under PM).
inline double modelSample(VoiceModel model, const ModelShape& m, double t, double dt) noexcept TF_NONBLOCKING {
    const double step = std::min(std::abs(dt), 0.5);
    switch (model) {
    case VoiceModel::saw: {
        const double bent = t + m.bend / hba::dsp::kTwoPi * std::sin(hba::dsp::kTwoPi * t);
        return (2.0 * bent - 1.0) - hba::dsp::polyBlep(t, step);
    }
    case VoiceModel::glottal: {
        // Exact DC-free Rosenberg/LF glottal flow pulse: C^1 smooth at wrap & closure, zero aliasing, warm -12 dB/oct.
        double p = 0.0;
        if (t < m.glottalOq) {
            const double u = hba::dsp::kPi * (t / m.glottalOq);
            p = 0.5 * (1.0 - std::cos(u)) * std::sin(u);
        }
        return m.glottalNorm * (p - m.glottalDc);
    }
    case VoiceModel::tri: {
        // Pure analog triangle smoothly warmed via soft sinusoidal wave-bend.
        const double tri = 1.0 - 4.0 * std::abs(t - 0.5);
        if (m.triFold <= 1.0e-5)
            return tri;
        const double k = 1.0 + 1.65 * m.triFold;
        return std::sin(k * (0.5 * hba::dsp::kPi) * tri);
    }
    case VoiceModel::pulse:
        return hba::dsp::polyBlepPulse(t, step, m.width) - m.pulseDc;
    case VoiceModel::hyper:
        // Side stack voices (stack > 1) add detuned PolyBLEP saws around the 7-saw hyper centre without comb hollowing.
        return (2.0 * t - 1.0) - hba::dsp::polyBlep(t, step);
    case VoiceModel::pd: {
        const double raw = (1.0 - t) * (1.0 - std::cos(hba::dsp::kTwoPi * m.pdK * t));
        return 1.15 * (raw - m.pdDc);
    }
    case VoiceModel::formant: {
        // Warm low-pass-tilted vocal-FM packet with smooth control-rate anti-aliasing.
        const double ang = hba::dsp::kTwoPi * t;
        const double c = std::cos(ang);
        const double env = 0.5 * (1.0 - c) * std::exp(-m.fsSkirt * (1.0 + c));
        const double kEff = std::min(m.fsK, m.fsMaxK);
        const double pkt = m.fsNorm * env * std::sin(hba::dsp::kTwoPi * kEff * (t - 0.5));
        return 0.52 * std::sin(ang) + 0.64 * pkt;
    }
    case VoiceModel::sine:
        break;
    }
    return std::sin(hba::dsp::kTwoPi * t);
}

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

// Per-sample filter controls for Filter A (Reach). Shared FilterCoefs live in Engine::Impl scratch
// storage so built-in models never zero-initialise large FilterCoefs structs per oversampled sample.
struct FilterControls {
    double cutoffHz = 1000.0;
    double g = 0.0;
    double res = 0.0;
    double drive = 1.0;
    ReachCoefs clean{};
    hba::dsp::SvfCoefs svf{};
    const hba::dsp::FilterCoefs* sharedFrom = nullptr;
    const hba::dsp::FilterCoefs* sharedTo = nullptr;
};

inline bool usesSvf(FilterType t) noexcept TF_NONBLOCKING { return t == FilterType::lowpass || t == FilterType::notch; }

// The controls for one sample, with only the coefficients the playing types use.
inline FilterControls filterControls(double cutoffHz, double g, double res, double drive, FilterType from,
                                     FilterType to, const hba::dsp::FilterRate& rate, hba::dsp::FilterCoefs& sharedFrom,
                                     hba::dsp::FilterCoefs& sharedTo) noexcept TF_NONBLOCKING {
    FilterControls c{cutoffHz, g, res, drive, {}, {}, nullptr, nullptr};
    if (from == FilterType::clean || to == FilterType::clean)
        c.clean = reachCoefs(g);
    if (usesSvf(from) || usesSvf(to))
        c.svf = hba::dsp::SvfCoefs::fromGK(g, svfDamping(res));
    if (isSharedFilter(to)) {
        sharedTo.set({filterTypeToSharedModel(to), cutoffHz, res, 0.5, true}, rate);
        c.sharedTo = &sharedTo;
    }
    if (isSharedFilter(from)) {
        if (from == to) {
            c.sharedFrom = c.sharedTo;
        } else {
            sharedFrom.set({filterTypeToSharedModel(from), cutoffHz, res, 0.5, true}, rate);
            c.sharedFrom = &sharedFrom;
        }
    }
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
            return shared_[slot].process(isTo ? *c.sharedTo : *c.sharedFrom, in, stereoSign);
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
        const double g = 1.0 + 1.8 * amount;
        constexpr double kBias = 0.24;
        const double tb = std::tanh(kBias);
        const double peakSpan = 0.5 * (std::tanh(g + kBias) - std::tanh(-g + kBias));
        const double sat = 0.90 * (std::tanh(g * x + kBias) - tb) / std::max(peakSpan, 1.0e-6);
        dc_ += dcCoef_ * (sat - dc_);
        const double wet = sat - dc_;
        return (1.0 - amount) * x + amount * wet;
    }

  private:
    double dcCoef_ = 1.5e-4;
    double dc_ = 0.0;
};

} // namespace tf::dsp
