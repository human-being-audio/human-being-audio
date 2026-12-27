// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9 inter-filter ADAA2 saturation bank built on shared hba::dsp primitives:
//   - Dual-ceiling asymmetric tube/diode curves (2:1 Light, 7.6:1 Soft, 4.0:1 Tube)
//   - Exact C^1 parabolic soft clipper (0% THD below -6 dBFS)
//   - Sine wavefolder, modulo Digital Wrap, hard asymmetric clip, rectifier and soft bounce
//   - Bit/rate reduction, key-tracked Rate+Follow rate reduction and the five hba::dsp spice drives
//   - Constant-perceived-loudness reciprocal exponential drive/makeup + 14 Hz DC blocker
#pragma once

#include "vl/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/last_value.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/spice_drive.h>

#include <algorithm>
#include <cmath>

namespace vl::detail {

// The engine rate HBA-2X9 was voiced at (48 kHz at the default 2x). A constant that has to be per sample is
// set from this rate and scaled to the rate the engine runs, so it sounds the same at every oversampling
// factor (and at every host rate) as it did here.
inline constexpr double kReferenceEngineRate = 96000.0;

class ChannelSaturator {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sr_ = std::max(sampleRate, 8000.0);
        dcCoef_ = std::exp(-hba::dsp::kTwoPi * 14.0 / sr_);
        holdScale_ = sr_ / kReferenceEngineRate;
        spice_.prepare(sr_);
        reset();
    }

    // Bit/Rate's sample-and-hold rate in Hz at a drive (0..1): the same at every engine rate.
    static double bitRateHoldHz(double drive01) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(drive01, 0.0, 1.0);
        return kReferenceEngineRate / (1.0 + d * d * 24.0);
    }

    void reset() noexcept HBA_NONBLOCKING {
        asymLight_.reset();
        asymSoft_.reset();
        asymTube_.reset();
        hard_.reset();
        para_.reset();
        sine_.reset();
        wrap_.reset();
        rect_.reset();
        bounce_.reset();
        rateFollow_.reset();
        spice_.reset();
        dcX1_ = 0.0;
        dcY1_ = 0.0;
        srCounter_ = 0.0;
        srHeld_ = 0.0;
        srFresh_ = true;
    }

    double process(double x, SatType type, double drive01, double voiceFreqHz = 110.0) noexcept HBA_NONBLOCKING {
        if (!std::isfinite(x))
            return 0.0;
        if (type == SatType::off || drive01 <= 0.001)
            return x;

        const double d = std::clamp(drive01, 0.0, 1.0);
        const auto dm = driveMakeup_(
            [](double at) noexcept HBA_NONBLOCKING { return hba::dsp::reciprocalDriveMakeup(at, 2.25, 0.52); }, d);

        double y = x;
        switch (type) {
        case SatType::off:
            return x;

        case SatType::lightAsym: {
            const double u = x * (0.95 * dm.inGain);
            y = asymLight_.process(u) * (1.28 * dm.outGain);
            break;
        }

        case SatType::softAsym: {
            const double u = x * (0.85 * dm.inGain);
            y = asymSoft_.process(u) * (1.85 * dm.outGain);
            break;
        }

        case SatType::tubeAsym: {
            const double u = x * (1.15 * dm.inGain);
            y = asymTube_.process(u) * (1.55 * dm.outGain);
            break;
        }

        case SatType::hardAsym: {
            const double bias = 0.42 * d;
            const double u = x * (1.35 * dm.inGain) + bias;
            y = (hard_.process(u) - hba::dsp::HardClipShaper::eval(bias)) * (1.05 * dm.outGain);
            break;
        }

        case SatType::parabolicC1: {
            const double u = x * (0.85 * dm.inGain);
            y = para_.process(u) * (1.22 * dm.outGain);
            break;
        }

        case SatType::sineFold: {
            const double u = x * (1.15 * dm.inGain);
            y = sine_.process(u) * (0.95 * std::exp(-d * 0.45));
            break;
        }

        case SatType::digitalWrap: {
            const double u = x * (0.95 * dm.inGain);
            y = wrap_.process(u) * (0.95 * std::exp(-d * 0.42));
            break;
        }

        case SatType::bitRate: {
            // Holds for (1 + 24 d^2) samples of the reference rate (bitRateHoldHz), counted at this rate.
            const double rateDiv = (1.0 + d * d * 24.0) * holdScale_;
            srCounter_ += 1.0;
            if (srFresh_ || srCounter_ >= rateDiv) {
                srCounter_ = srFresh_ ? 0.0 : srCounter_ - rateDiv;
                srFresh_ = false;
                if (srCounter_ >= rateDiv) // a hold shorter than a sample (low drive at a low rate)
                    srCounter_ = std::fmod(srCounter_, rateDiv);
                const double bits = 14.0 - d * 10.2;
                const double levels = std::exp2(bits);
                const double clamped = std::clamp(x * (1.0 + 0.8 * d), -1.2, 1.2);
                srHeld_ = std::round(clamped * levels) / levels;
            }
            y = srHeld_;
            break;
        }

        case SatType::rectifier: {
            const double u = x * (1.15 * dm.inGain);
            y = rect_.process(u) * (1.35 * dm.outGain);
            break;
        }

        case SatType::softBounce: {
            const double u = x * (1.10 * dm.inGain);
            y = bounce_.process(u) * (1.05 * std::exp(-d * 0.35));
            break;
        }

        case SatType::rateFollow: {
            // Key-tracked sample-rate reduction: aliasing tracks every MIDI note in tune!
            const double ratio = 2.5 + 28.0 * (1.0 - d) * (1.0 - d);
            const double clkHz = std::clamp(voiceFreqHz * ratio, 120.0, sr_);
            y = rateFollow_.process(x, clkHz, sr_, std::clamp(0.35 + 0.65 * d, 0.0, 1.0), 0.0);
            break;
        }

        case SatType::mintDrive:
            y = spice_.process(x, d, hba::dsp::SpiceModel::mint);
            break;

        case SatType::curryDrive:
            y = spice_.process(x, d, hba::dsp::SpiceModel::curry);
            break;

        case SatType::saffronFuzz:
            y = spice_.process(x, d, hba::dsp::SpiceModel::saffron);
            break;

        case SatType::onionBite:
            y = spice_.process(x, d, hba::dsp::SpiceModel::onion);
            break;

        case SatType::chiliMetal:
            y = spice_.process(x, d, hba::dsp::SpiceModel::chili);
            break;
        }

        // Clean 14 Hz DC blocker ensures asymmetric/rectified harmonics never leak DC into Filter 2
        const double dcOut = y - dcX1_ + dcCoef_ * dcY1_;
        dcX1_ = y;
        dcY1_ = dcOut;
        return hba::dsp::softGuard(dcOut, 2.2, 3.6);
    }

  private:
    hba::dsp::Adaa2<hba::dsp::AsymLightShaper> asymLight_{};
    hba::dsp::Adaa2<hba::dsp::AsymSoftShaper> asymSoft_{};
    hba::dsp::Adaa2<hba::dsp::AsymMiddleShaper> asymTube_{};
    hba::dsp::Adaa2<hba::dsp::HardClipShaper> hard_{};
    hba::dsp::Adaa2<hba::dsp::ParabolicClipShaper> para_{};
    hba::dsp::Adaa2<hba::dsp::SineFoldShaper> sine_{};
    hba::dsp::Adaa2<hba::dsp::ModuloWrapShaper> wrap_{};
    hba::dsp::Adaa2<hba::dsp::RectifierShaper> rect_{};
    hba::dsp::Adaa2<hba::dsp::SoftBounceShaper> bounce_{};
    hba::dsp::KeyTrackRateReducer rateFollow_{};
    hba::dsp::SpiceOverdrive spice_{};
    hba::dsp::LastValue<1, hba::dsp::DriveMakeup> driveMakeup_{};

    double sr_ = 48000.0;
    double holdScale_ = 0.5;
    double dcCoef_ = 0.998;
    double dcX1_ = 0.0;
    double dcY1_ = 0.0;
    double srCounter_ = 0.0;
    double srHeld_ = 0.0;
    bool srFresh_ = true; // nothing held yet: the first sample is taken at once
};

} // namespace vl::detail
