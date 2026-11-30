// SPDX-License-Identifier: GPL-3.0-or-later
// Clean-room stompbox-voiced "Spice" overdrives (pre-EQ -> ADAA2 nonlinear core ->
// post-EQ/cab voicing) and key-trackable sample-rate reducer ("Rate+Follow").
// Zero heap allocation, strictly [[clang::nonblocking]].
#pragma once

#include <hba/dsp/adaa.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hba::dsp {

enum class SpiceModel : std::uint8_t {
    mint = 0,    // Clean glassy studio presence overdrive (Parabolic C^1)
    curry = 1,   // Tight mid-humped tube screamer (4:1 asym tube + sub restore)
    saffron = 2, // Scooped tight neuro fuzz (7.6:1 asym diode + upper bite)
    onion = 3,   // Nasal vocal octave-fuzz bite (Rectifier + Tanh hybrid)
    pepper = 4,  // Upper-mid presence rail-bounce grind (Soft Bounce)
    chili = 5,   // Brutal tight sub-safe metal fuzz (cascaded Asym + Clip)
};

// Mono pre/post-EQ voiced stompbox overdrive (instantiate 1 per voice or 2 for stereo).
class SpiceOverdrive {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sr_ = std::max(sampleRate, 8000.0);
        // Mint: clean glassy presence
        mintPre_ = BiquadCoefs::peak(std::min(1800.0, 0.35 * sr_), 0.85, 2.5, sr_);
        mintPost_ = BiquadCoefs::highShelf(std::min(6200.0, 0.36 * sr_), 0.707, 1.8, sr_);

        // Curry: tight mid-humped screamer + bass restore
        curryPreLo_ = BiquadCoefs::lowShelf(std::min(150.0, 0.25 * sr_), 0.75, -3.5, sr_);
        curryPreMid_ = BiquadCoefs::peak(std::min(780.0, 0.32 * sr_), 1.05, 6.2, sr_);
        curryPostLp_ = BiquadCoefs::lowpass(std::min(4400.0, 0.38 * sr_), 0.78, sr_);
        curryPostLo_ = BiquadCoefs::lowShelf(std::min(125.0, 0.25 * sr_), 0.75, 3.2, sr_);

        // Saffron: scooped neuro fuzz
        saffronPre_ = BiquadCoefs::peak(std::min(280.0, 0.30 * sr_), 1.15, -4.2, sr_);
        saffronBite_ = BiquadCoefs::peak(std::min(2300.0, 0.36 * sr_), 1.05, 5.2, sr_);
        saffronPost_ = BiquadCoefs::lowpass(std::min(5600.0, 0.38 * sr_), 0.75, sr_);

        // Onion: vocal octave-fuzz
        onionPre_ = BiquadCoefs::peak(std::min(1250.0, 0.34 * sr_), 1.65, 6.8, sr_);
        onionPost_ = BiquadCoefs::lowpass(std::min(3800.0, 0.36 * sr_), 0.85, sr_);

        // Pepper: presence rail-bounce grind
        pepperPre_ = BiquadCoefs::peak(std::min(2700.0, 0.36 * sr_), 1.10, 5.4, sr_);
        pepperPost_ = BiquadCoefs::lowpass(std::min(6800.0, 0.38 * sr_), 0.72, sr_);

        // Chili: sub-tight brutal metal stack
        chiliPreLo_ = BiquadCoefs::lowShelf(std::min(115.0, 0.25 * sr_), 0.80, -4.5, sr_);
        chiliPreMid_ = BiquadCoefs::peak(std::min(1650.0, 0.35 * sr_), 1.15, 7.0, sr_);
        chiliPostLp_ = BiquadCoefs::lowpass(std::min(4900.0, 0.38 * sr_), 0.82, sr_);
        chiliPostLo_ = BiquadCoefs::lowShelf(std::min(72.0, 0.25 * sr_), 0.80, 4.0, sr_);

        dc_.prepare(22.0, sr_);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        pre1_.reset();
        pre2_.reset();
        post1_.reset();
        post2_.reset();
        parabolic_.reset();
        asymTube_.reset();
        asymSoft_.reset();
        rect_.reset();
        tanh_.reset();
        bounce_.reset();
        clip_.reset();
        dc_.reset();
    }

    double process(double x, double drive01, SpiceModel model) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(drive01, 0.0, 1.0);
        const double inGain = 1.0 + 7.5 * d * d + 1.5 * d;
        const double makeup = 1.0 / (1.0 + 0.55 * d);
        double y = x;

        switch (model) {
        case SpiceModel::mint: {
            const double pre = pre1_.process(mintPre_, x);
            const double sat = parabolic_.process(pre * (1.0 + 4.2 * d));
            y = post1_.process(mintPost_, sat) * (1.0 / (1.0 + 0.30 * d));
            break;
        }
        case SpiceModel::curry: {
            const double pre = pre2_.process(curryPreMid_, pre1_.process(curryPreLo_, x));
            const double sat = dc_.process(asymTube_.process(pre * inGain * 0.85) * 1.45);
            y = post2_.process(curryPostLo_, post1_.process(curryPostLp_, sat)) * makeup;
            break;
        }
        case SpiceModel::saffron: {
            const double pre = pre2_.process(saffronBite_, pre1_.process(saffronPre_, x));
            const double sat = dc_.process(asymSoft_.process(pre * inGain * 0.72) * 1.85);
            y = post1_.process(saffronPost_, sat) * makeup;
            break;
        }
        case SpiceModel::onion: {
            const double pre = pre1_.process(onionPre_, x);
            const double u = pre * (1.0 + 5.8 * d);
            const double oct = rect_.process(u);
            const double body = tanh_.process(u * 0.85);
            const double sat = dc_.process(0.55 * oct + 0.65 * body);
            y = post1_.process(onionPost_, sat) * makeup;
            break;
        }
        case SpiceModel::pepper: {
            const double pre = pre1_.process(pepperPre_, x);
            const double sat = bounce_.process(pre * (1.0 + 6.5 * d));
            y = post1_.process(pepperPost_, sat) * (1.0 / (1.0 + 0.35 * d));
            break;
        }
        case SpiceModel::chili: {
            const double pre = pre2_.process(chiliPreMid_, pre1_.process(chiliPreLo_, x));
            const double stg1 = dc_.process(asymSoft_.process(pre * inGain * 0.82) * 1.95);
            const double stg2 = clip_.process(stg1 * (1.0 + 1.8 * d));
            y = post2_.process(chiliPostLo_, post1_.process(chiliPostLp_, stg2)) * (0.85 * makeup);
            break;
        }
        }
        return softS1Limit(y, 1.8);
    }

  private:
    double sr_ = 48000.0;
    BiquadCoefs mintPre_{}, mintPost_{};
    BiquadCoefs curryPreLo_{}, curryPreMid_{}, curryPostLp_{}, curryPostLo_{};
    BiquadCoefs saffronPre_{}, saffronBite_{}, saffronPost_{};
    BiquadCoefs onionPre_{}, onionPost_{};
    BiquadCoefs pepperPre_{}, pepperPost_{};
    BiquadCoefs chiliPreLo_{}, chiliPreMid_{}, chiliPostLp_{}, chiliPostLo_{};

    BiquadState pre1_{}, pre2_{}, post1_{}, post2_{};
    Adaa2<ParabolicClipShaper> parabolic_{};
    Adaa2<AsymMiddleShaper> asymTube_{};
    Adaa2<AsymSoftShaper> asymSoft_{};
    Adaa2<RectifierShaper> rect_{};
    Adaa2<TanhShaper> tanh_{};
    Adaa2<SoftBounceShaper> bounce_{};
    Adaa2<HardClipShaper> clip_{};
    DcBlocker dc_{};
};

// Key-Tracked / Free Sample-Rate Reducer ("Rate+Follow").
// When driven with clockHz = noteHz * harmonicRatio, its aliasing tracks every
// MIDI pitch strictly in tune for melodic metallic neuro/riddim textures.
class KeyTrackRateReducer {
  public:
    void reset() noexcept HBA_NONBLOCKING {
        phase_ = 0.0;
        held_ = 0.0;
        prevHeld_ = 0.0;
        smooth_ = 0.0;
    }

    // clockHz: effective sample-and-hold clock (clamped to [80 Hz, sampleRate]).
    // mix: blends from clean dry (0) to full sample-and-hold crush (1).
    // bitDepth: above 1 also quantizes each held sample to 2..16 bits; 0 (default) leaves it unquantized.
    double process(double x, double clockHz, double sampleRate, double mix = 1.0,
                   double bitDepth = 0.0) noexcept HBA_NONBLOCKING {
        const double sr = std::max(sampleRate, 8000.0);
        const double clk = std::clamp(clockHz, 80.0, sr);
        const double inc = clk / sr;
        phase_ += inc;
        if (phase_ >= 1.0) {
            phase_ -= std::floor(phase_);
            prevHeld_ = held_;
            double q = x;
            if (bitDepth > 1.0) {
                const double levels = std::pow(2.0, std::clamp(bitDepth, 2.0, 16.0));
                q = std::round(x * levels) / levels;
            }
            held_ = q;
        }
        // Subtle 1-sample stair-edge smoothing keeps DC/ultrasonic glare musical without dulling metallic bite
        const double wet = 0.86 * held_ + 0.14 * prevHeld_;
        smooth_ += 0.65 * (wet - smooth_);
        const double m = std::clamp(mix, 0.0, 1.0);
        return x + m * (smooth_ - x);
    }

  private:
    double phase_ = 0.0;
    double held_ = 0.0;
    double prevHeld_ = 0.0;
    double smooth_ = 0.0;
};

} // namespace hba::dsp
