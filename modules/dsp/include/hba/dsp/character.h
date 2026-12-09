// SPDX-License-Identifier: GPL-3.0-or-later
// Reusable stereo Character engine inspired by DSP56300 hardware color stages:
//   - Clean:        bit-transparent bypass
//   - Vintage Air:  gentle +1.65 dB @ 16.5 kHz high-shelf (hardware BLIT air sheen)
//   - Sub Boost: +3.8 dB @ 68 Hz low-shelf + -1.5 dB @ 285 Hz mud dip + parabolic soft clip
//   - Disperser:      8-pole flat-magnitude allpass phase smear (pairs at 82 / 132 / 215 / 355 Hz)
//   - Fixed-Pt 24:    S1 headroom limiting + TPDF-dithered rounding to 1/16384 steps + 13.5 kHz air shelf
//   - Bass Enhancer:  +4.4 dB @ 58 Hz peak + tanh-saturated (odd-harmonic) sub below 155 Hz
//   - Stereo Widener: sub-safe (above 175 Hz only) side lift + allpass-decorrelated side
//   - Speaker Cab:    zero-latency cabinet EQ (108 Hz lift, 380 Hz scoop, 2.2 kHz presence, 6.8 kHz LP) + soft clip
//
// prepare() sets every coefficient for the sample rate (Hz) and resets state; process() runs one stereo
// sample in place. Switching mode does not clear the other modes' filter state.
#pragma once

#include <hba/dsp/adaa.h>
#include <hba/dsp/allpass.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/random.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hba::dsp {

enum class CharacterMode : std::uint8_t {
    clean = 0,
    vintageAir = 1,
    analogBoost = 2,
    disperser = 3,
    fixedPoint24 = 4,
    bassEnhancer = 5,
    stereoWidener = 6,
    speakerCab = 7,
};

class CharacterStage {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        airCoefs_ = BiquadCoefs::highShelf(std::min(16500.0, 0.38 * sr), 0.707, 1.65, sr);
        boostLowCoefs_ = BiquadCoefs::lowShelf(std::min(68.0, 0.25 * sr), 0.85, 3.8, sr);
        boostDipCoefs_ = BiquadCoefs::peak(std::min(285.0, 0.35 * sr), 1.15, -1.5, sr);
        fpAirCoefs_ = BiquadCoefs::highShelf(std::min(13500.0, 0.36 * sr), 0.75, 1.1, sr);

        bassLowCoefs_ = BiquadCoefs::peak(std::min(58.0, 0.22 * sr), 1.05, 4.4, sr);
        bassSplitCoefs_ = BiquadCoefs::lowpass(std::min(155.0, 0.25 * sr), 0.707, sr);
        wideSplitCoefs_ = BiquadCoefs::highpass(std::min(175.0, 0.25 * sr), 0.707, sr);
        wideApL_.setFreq(std::min(480.0, 0.32 * sr), sr);
        wideApR_.setFreq(std::min(1180.0, 0.34 * sr), sr);

        cabLowCoefs_ = BiquadCoefs::peak(std::min(108.0, 0.25 * sr), 0.95, 3.4, sr);
        cabScoopCoefs_ = BiquadCoefs::peak(std::min(380.0, 0.32 * sr), 1.25, -3.5, sr);
        cabPresCoefs_ = BiquadCoefs::peak(std::min(2200.0, 0.36 * sr), 1.15, 2.8, sr);
        cabLpCoefs_ = BiquadCoefs::lowpass(std::min(6800.0, 0.38 * sr), 0.78, sr);

        constexpr std::array<double, 4> kDispHz{82.0, 132.0, 215.0, 355.0};
        for (std::size_t i = 0; i < 4u; ++i) {
            dispL_[i].setFreq(kDispHz[i], sr);
            dispR_[i].setFreq(kDispHz[i], sr);
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        airL_.reset();
        airR_.reset();
        boostLowL_.reset();
        boostLowR_.reset();
        boostDipL_.reset();
        boostDipR_.reset();
        fpAirL_.reset();
        fpAirR_.reset();
        bassLowL_.reset();
        bassLowR_.reset();
        bassSplitL_.reset();
        bassSplitR_.reset();
        wideHpL_.reset();
        wideHpR_.reset();
        wideApL_.reset();
        wideApR_.reset();
        cabLowL_.reset();
        cabLowR_.reset();
        cabScoopL_.reset();
        cabScoopR_.reset();
        cabPresL_.reset();
        cabPresR_.reset();
        cabLpL_.reset();
        cabLpR_.reset();
        for (std::size_t i = 0; i < 4u; ++i) {
            dispL_[i].reset();
            dispR_[i].reset();
        }
        ditherRng_.seed(0xD174E711u);
    }

    void process(double& left, double& right, CharacterMode mode) noexcept HBA_NONBLOCKING {
        switch (mode) {
        case CharacterMode::clean:
            return;

        case CharacterMode::vintageAir:
            left = airL_.process(airCoefs_, left);
            right = airR_.process(airCoefs_, right);
            return;

        case CharacterMode::analogBoost: {
            double l = boostDipL_.process(boostDipCoefs_, boostLowL_.process(boostLowCoefs_, left));
            double r = boostDipR_.process(boostDipCoefs_, boostLowR_.process(boostLowCoefs_, right));
            left = ParabolicClipShaper::eval(l * 0.92) * 1.05;
            right = ParabolicClipShaper::eval(r * 0.92) * 1.05;
            return;
        }

        case CharacterMode::disperser: {
            double l = left;
            double r = right;
            for (std::size_t i = 0; i < 4u; ++i) {
                l = dispL_[i].process(l);
                r = dispR_[i].process(r);
            }
            left = l;
            right = r;
            return;
        }

        case CharacterMode::fixedPoint24: {
            double l = softS1Limit(left * 1.18, 1.0) * (1.0 / 1.15);
            double r = softS1Limit(right * 1.18, 1.0) * (1.0 / 1.15);
            constexpr double kLevels = 16384.0;
            const double dL = (ditherRng_.nextBipolar() + ditherRng_.nextBipolar()) * (0.5 / kLevels);
            const double dR = (ditherRng_.nextBipolar() + ditherRng_.nextBipolar()) * (0.5 / kLevels);
            l = std::round((l + dL) * kLevels) / kLevels;
            r = std::round((r + dR) * kLevels) / kLevels;
            left = fpAirL_.process(fpAirCoefs_, l);
            right = fpAirR_.process(fpAirCoefs_, r);
            return;
        }

        case CharacterMode::bassEnhancer: {
            const double subL = bassSplitL_.process(bassSplitCoefs_, left);
            const double subR = bassSplitR_.process(bassSplitCoefs_, right);
            const double harmL = std::tanh(subL * 2.2) - subL;
            const double harmR = std::tanh(subR * 2.2) - subR;
            const double liftedL = bassLowL_.process(bassLowCoefs_, left) + 0.38 * harmL;
            const double liftedR = bassLowR_.process(bassLowCoefs_, right) + 0.38 * harmR;
            left = softS1Limit(liftedL, 1.6);
            right = softS1Limit(liftedR, 1.6);
            return;
        }

        case CharacterMode::stereoWidener: {
            // Sub-safe stereo widener: <175 Hz untouched, >175 Hz gets phase-decorrelated side lift
            const double hiL = wideHpL_.process(wideSplitCoefs_, left);
            const double hiR = wideHpR_.process(wideSplitCoefs_, right);
            const double loL = left - hiL;
            const double loR = right - hiR;
            const double apL = wideApL_.process(hiL);
            const double apR = wideApR_.process(hiR);
            const double mid = 0.5 * (hiL + hiR);
            const double side = 0.5 * (hiL - hiR) * 1.38 + 0.24 * (apL - apR);
            left = loL + mid + side;
            right = loR + mid - side;
            return;
        }

        case CharacterMode::speakerCab: {
            double l = cabLowL_.process(cabLowCoefs_, left);
            double r = cabLowR_.process(cabLowCoefs_, right);
            l = cabScoopL_.process(cabScoopCoefs_, l);
            r = cabScoopR_.process(cabScoopCoefs_, r);
            l = cabPresL_.process(cabPresCoefs_, l);
            r = cabPresR_.process(cabPresCoefs_, r);
            l = cabLpL_.process(cabLpCoefs_, l);
            r = cabLpR_.process(cabLpCoefs_, r);
            left = ParabolicClipShaper::eval(l * 0.94) * 1.04;
            right = ParabolicClipShaper::eval(r * 0.94) * 1.04;
            return;
        }
        }
    }

  private:
    BiquadCoefs airCoefs_{};
    BiquadCoefs boostLowCoefs_{};
    BiquadCoefs boostDipCoefs_{};
    BiquadCoefs fpAirCoefs_{};
    BiquadCoefs bassLowCoefs_{};
    BiquadCoefs bassSplitCoefs_{};
    BiquadCoefs wideSplitCoefs_{};
    BiquadCoefs cabLowCoefs_{};
    BiquadCoefs cabScoopCoefs_{};
    BiquadCoefs cabPresCoefs_{};
    BiquadCoefs cabLpCoefs_{};

    BiquadState airL_{}, airR_{};
    BiquadState boostLowL_{}, boostLowR_{};
    BiquadState boostDipL_{}, boostDipR_{};
    BiquadState fpAirL_{}, fpAirR_{};
    BiquadState bassLowL_{}, bassLowR_{};
    BiquadState bassSplitL_{}, bassSplitR_{};
    BiquadState wideHpL_{}, wideHpR_{};
    AllpassPair wideApL_{}, wideApR_{};
    BiquadState cabLowL_{}, cabLowR_{};
    BiquadState cabScoopL_{}, cabScoopR_{};
    BiquadState cabPresL_{}, cabPresR_{};
    BiquadState cabLpL_{}, cabLpR_{};
    std::array<AllpassPair, 4> dispL_{};
    std::array<AllpassPair, 4> dispR_{};
    XorShift32 ditherRng_{0xD174E711u};
};

} // namespace hba::dsp
