// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Stage 3: 24-Band Bark Perceptual Masking Clipper with 8x HIIR Oversampled ADAA2 ceiling.
//   - Precision mode: one latency across ALL 4 clip modes (Perceptual, Hard, Soft, Warm),
//     ALL oversampling factors (1x, 4x, 8x), and bypassed state!
//       * Perceptual: linear-phase 4-region Bark split (law::clipSplitDelay) + Bark-masking-allocated
//         Signalsmith lookahead peak shaving (26 smp) + HIIR ADAA2 ceiling catch (6 smp).
//       * Hard / Soft / Warm: an alignment delay of the same length + HIIR ADAA2 (6 smp).
//   - Direct mode: 0-sample latency (parallel 24-band Bark masking analyzer still updates telemetry
//     and guides Perceptual 4-region LR4 clipping without adding audio delay).
#pragma once

#include "cr/crest.h"
#include "fixed_delay.h"
#include "linear_split.h"
#include "path_fade.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/bark_masking.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oversampling.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace cr {

struct ClipConfig {
    bool enabled = true;
    bool precisionMode = true;
    ClipMode mode = ClipMode::perceptual;
    OversampleChoice oversample = OversampleChoice::x8;
    double driveDb = 0.0;
    double threshDb = -1.0;
    double knee01 = 0.35;
    double masking01 = 0.85;
    double mix01 = 1.0;
    double postTiltDb = 0.0;
};

namespace detail {

// Closed-form runtime-knee ADAA2 soft-clipper (exact C^2 softClip(u, knee, 1.0) antiderivatives).
class RuntimeSoftClipAdaa2 {
  public:
    void reset() noexcept HBA_NONBLOCKING {
        x1_ = x2_ = 0.0;
        f2_1_ = d1_1_ = 0.0;
        lastKnee_ = 0.72;
    }

    double process(double x0, double knee) noexcept HBA_NONBLOCKING {
        const double k = std::clamp(knee, 0.05, 0.995);
        // However little the knee moved: the differences below divide whatever the two knees disagree by.
        if (k != lastKnee_) {
            lastKnee_ = k;
            f2_1_ = ad2(x1_, k);
            const double diff = x1_ - x2_;
            d1_1_ = std::abs(diff) > 1.0e-5 ? (f2_1_ - ad2(x2_, k)) / diff : ad1(0.5 * (x1_ + x2_), k);
        }

        const double f2_0 = ad2(x0, k);
        const double diff01 = x0 - x1_;
        const double d1_0 = std::abs(diff01) > 1.0e-5 ? (f2_0 - f2_1_) / diff01 : ad1(0.5 * (x0 + x1_), k);
        const double diff02 = x0 - x2_;

        double y = 0.0;
        if (std::abs(diff02) > 1.0e-4) {
            y = 2.0 * (d1_0 - d1_1_) / diff02;
        } else {
            const double xBar = 0.5 * (x0 + x2_);
            const double delta = xBar - x1_;
            if (std::abs(delta) > 1.0e-4) {
                const double f2Bar = ad2(xBar, k);
                const double d1Bar = (f2Bar - f2_1_) / delta;
                y = 2.0 * (ad1(xBar, k) - d1Bar) / delta;
            } else {
                y = eval((x0 + x1_ + x2_) * (1.0 / 3.0), k);
            }
        }

        x2_ = x1_;
        x1_ = x0;
        f2_1_ = f2_0;
        d1_1_ = d1_0;
        return y;
    }

    static double eval(double u, double k) noexcept HBA_NONBLOCKING { return hba::dsp::softClip(u, k, 1.0); }

    static double ad1(double u, double k) noexcept HBA_NONBLOCKING {
        const double a = std::abs(u);
        if (a <= k)
            return 0.5 * a * a;
        const double r = 1.0 - k;
        const double t = a - k;
        return 0.5 * k * k + k * t + r * r * hba::dsp::TanhShaper::ad1(t / r);
    }

    static double ad2(double u, double k) noexcept HBA_NONBLOCKING {
        const double a = std::abs(u);
        double val = 0.0;
        if (a <= k) {
            val = (1.0 / 6.0) * a * a * a;
        } else {
            const double r = 1.0 - k;
            const double t = a - k;
            val = (1.0 / 6.0) * k * k * k + 0.5 * k * k * t + 0.5 * k * t * t +
                  r * r * r * hba::dsp::TanhShaper::ad2(t / r);
        }
        return u < 0.0 ? -val : val;
    }

  private:
    double x1_ = 0.0;
    double x2_ = 0.0;
    double f2_1_ = 0.0;
    double d1_1_ = 0.0;
    double lastKnee_ = 0.72;
};

// Fixed-capacity non-allocating monotonic-queue sliding minimum over `W` samples.
template <int MaxW> class FixedMovingMin {
  public:
    void prepare(int window) noexcept HBA_NONBLOCKING {
        window_ = std::clamp(window, 1, MaxW);
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        head_ = tail_ = count_ = 0;
        index_ = 0;
    }
    double process(double x) noexcept HBA_NONBLOCKING {
        const double v = std::isfinite(x) ? x : 1.0;
        const int cap = window_ + 1;
        while (count_ > 0) {
            const int back = tail_ == 0 ? cap - 1 : tail_ - 1;
            if (vals_[static_cast<std::size_t>(back)] < v)
                break;
            tail_ = back;
            --count_;
        }
        vals_[static_cast<std::size_t>(tail_)] = v;
        idxs_[static_cast<std::size_t>(tail_)] = index_;
        tail_ = (tail_ + 1 == cap) ? 0 : tail_ + 1;
        ++count_;
        while (idxs_[static_cast<std::size_t>(head_)] <= index_ - window_) {
            head_ = (head_ + 1 == cap) ? 0 : head_ + 1;
            --count_;
        }
        ++index_;
        return vals_[static_cast<std::size_t>(head_)];
    }

  private:
    std::array<double, MaxW + 1> vals_{};
    std::array<std::int64_t, MaxW + 1> idxs_{};
    int window_ = 1;
    int head_ = 0;
    int tail_ = 0;
    int count_ = 0;
    std::int64_t index_ = 0;
};

} // namespace detail

class ClipStage {
  public:
    static constexpr int kOsDelay = 6;
    static constexpr int kLaWindow = law::kBarkLookaheadSamples; // 27 -> 26 smp delay
    static constexpr int kLaDelay = kLaWindow - 1;               // 26 smp
    static_assert(kLaDelay + kOsDelay == law::kClipLookaheadDelay, "Precision's latency counts Stage 3's lookahead");

    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        barkIn_.prepare(sampleRate_);
        barkErr_.prepare(sampleRate_);
        for (std::size_t b = 0; b < 3; ++b)
            lr4SplitCoefs_[b] = hba::dsp::butterworth(law::kBarkClipSplitsHz[b], sampleRate_);

        const int lowHalf = law::lowSplitHalf(law::kBarkClipSplitsHz[0], sampleRate_);
        const int sincHalf = law::clipSincHalf(1, sampleRate_);
        splitL_.prepare(sampleRate_, lowHalf, sincHalf);
        splitR_.prepare(sampleRate_, lowHalf, sincHalf);
        law::ClipLowTaps low{};
        law::designLowSplit(low, law::kBarkClipSplitsHz[0], law::kBarkClipSplitsHz[0], sampleRate_);
        lowKernel_.set(low, lowHalf, detail::ringLength(lowHalf));
        for (std::size_t b = 1; b < 3; ++b) {
            law::ClipSincTaps window{}, sinc{};
            law::designSplitWindow(window, law::clipSincHalf(static_cast<int>(b), sampleRate_));
            law::designSincSplit(sinc, window, law::kBarkClipSplitsHz[b], sampleRate_);
            sincKernel_[b - 1].set(sinc, sincHalf, detail::ringLength(sincHalf));
        }
        precisionDelay_ = law::clipSplitDelay(sampleRate_) + law::kClipLookaheadDelay;

        os8L_.prepare(8);
        os8R_.prepare(8);
        os4L_.prepare(4);
        os4R_.prepare(4);

        dcL_.prepare(12.0, sampleRate_);
        dcR_.prepare(12.0, sampleRate_);

        dryAlignL_.setDelay(precisionDelay_);
        dryAlignR_.setDelay(precisionDelay_);
        nonPercAlignL_.setDelay(precisionDelay_ - kOsDelay);
        nonPercAlignR_.setDelay(precisionDelay_ - kOsDelay);
        os1PadL_.setDelay(kOsDelay - 1);
        os1PadR_.setDelay(kOsDelay - 1);

        for (int r = 0; r < 4; ++r) {
            const auto ur = static_cast<std::size_t>(r);
            bandDelayL_[ur].setDelay(kLaDelay);
            bandDelayR_[ur].setDelay(kLaDelay);
            bandMin_[ur].prepare(kLaWindow);
        }

        // Ultra-fast 1.2 ms release per Bark region eliminates pumping while preventing harmonic splatter.
        barkRelCoef_ = hba::dsp::onePoleCoef(0.0012, 1.0 / sampleRate_);
        directRelCoef_ = hba::dsp::onePoleCoef(0.0040, 1.0 / sampleRate_);
        shaveRelCoef_ = hba::dsp::onePoleCoef(0.080, 1.0 / sampleRate_);
        shaveEnvRelCoef_ = hba::dsp::onePoleCoef(0.008, 1.0 / sampleRate_);
        splitFade_.prepare(sampleRate_);
        dryFade_.prepare(sampleRate_);
        glideCoef_ = hba::dsp::onePoleCoef(0.008, 1.0 / sampleRate_);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        barkIn_.reset();
        barkErr_.reset();
        splitL_.reset();
        splitR_.reset();

        resetSplits();
        splitFade_.reset();
        resetDryAllpasses();
        dryFade_.reset();

        os8L_.reset();
        os8R_.reset();
        os4L_.reset();
        os4R_.reset();
        hardAdaaL_.reset();
        hardAdaaR_.reset();
        softAdaaL_.reset();
        softAdaaR_.reset();
        warmAdaaL_.reset();
        warmAdaaR_.reset();
        percAdaaL_.reset();
        percAdaaR_.reset();

        dcL_.reset();
        dcR_.reset();
        tiltL_.reset();
        tiltR_.reset();

        dryAlignL_.reset();
        dryAlignR_.reset();
        nonPercAlignL_.reset();
        nonPercAlignR_.reset();
        os1PadL_.reset();
        os1PadR_.reset();
        wasBypassed_ = false;
        configured_ = false;
        settle();
        lastMode_ = cfg_.mode;
        lastOversample_ = cfg_.oversample;

        for (int r = 0; r < 4; ++r) {
            const auto ur = static_cast<std::size_t>(r);
            bandDelayL_[ur].reset();
            bandDelayR_[ur].reset();
            bandMin_[ur].reset();
            for (auto& x : bandBox_[ur])
                x = 1.0;
            bandBoxSum_[ur] = static_cast<double>(kLaWindow);
            bandBoxPos_[ur] = 0;
            bandRel_[ur] = 1.0;
            bandPrevReq_[ur] = 1.0;
            directEnv_[ur] = 1.0;
        }
        for (auto& x : regionMask_)
            x = 1.0e-6;
        for (auto& x : regionMaskPow_)
            x = 1.0;
        cachedMaskExpo_ = -1.0;
        for (auto& x : barkHeadroomDb_)
            x = 24.0f;
        shaveDb_ = 0.0;
        shaveInEnv_ = 0.0;
        shaveOutEnv_ = 0.0;
    }

    // Whether `cfg` moves to another path, whose filters start empty.
    bool switches(const ClipConfig& cfg) const noexcept HBA_NONBLOCKING {
        return cfg.enabled != cfg_.enabled || cfg.mode != cfg_.mode || cfg.oversample != cfg_.oversample;
    }

    const ClipConfig& config() const noexcept HBA_NONBLOCKING { return cfg_; }

    void updateConfig(const ClipConfig& cfg) noexcept HBA_NONBLOCKING {
        const bool first = !configured_;
        if (first || cfg.driveDb != cfg_.driveDb)
            to_.drive = hba::dsp::dbToGain(std::clamp(cfg.driveDb, 0.0, 24.0));
        if (first || cfg.threshDb != cfg_.threshDb)
            to_.thresh = std::max(hba::dsp::dbToGain(std::clamp(cfg.threshDb, -18.0, 0.0)), 0.05);
        if (first || cfg.postTiltDb != cfg_.postTiltDb)
            to_.tilt = law::TiltCoefs::make(std::abs(cfg.postTiltDb) > 1.0e-4 ? cfg.postTiltDb : 0.0, sampleRate_);
        to_.mix = cfg.mix01 > 1.0e-6 ? std::min(cfg.mix01, 1.0) : 0.0;
        to_.knee = cfg.knee01;
        cfg_ = cfg;
        configured_ = true;
        gliding_ = !(now_ == to_);
        if (first)
            settle();
        const double expo = 0.75 * std::clamp(cfg.masking01, 0.0, 1.0);
        if (std::abs(expo - cachedMaskExpo_) > 1.0e-6) {
            cachedMaskExpo_ = expo;
            refreshRegionMaskPow();
        }
    }

    void process(double& left, double& right) noexcept HBA_NONBLOCKING {
        const double rawL = left;
        const double rawR = right;

        // Always feed the real-time 24-band Bark masking analyzer (zero audio delay).
        if (barkIn_.processSample(static_cast<float>(rawL), static_cast<float>(rawR)))
            refreshBarkRegions();

        const bool bypassed = !cfg_.enabled || !mixed();
        double dryL = rawL;
        double dryR = rawR;
        std::array<double, 4> regL{};
        std::array<double, 4> regR{};
        if (cfg_.precisionMode) {
            dryL = dryAlignL_.process(rawL);
            dryR = dryAlignR_.process(rawR);
        } else if (turnsPhase() || !splitFade_.off()) {
            // Perceptual's four regions sum to the input with its phase turned, so its dry is that sum.
            if (splitFade_.off())
                resetSplits();
            splitDirect(rawL, rawR, regL, regR);
            const double split = splitFade_.step(turnsPhase());
            dryL += split * (regL[0] + regL[1] + regL[2] + regL[3] - rawL);
            dryR += split * (regR[0] + regR[1] + regR[2] + regR[3] - rawR);
        }

        if (bypassed) {
            if (!wasBypassed_) {
                resetShaperState();
                for (auto& x : barkHeadroomDb_)
                    x = 36.0f;
                wasBypassed_ = true;
            }
            if (gliding_)
                settle();
            // Keep alignment lines synchronized when toggled off.
            if (cfg_.precisionMode) {
                (void)nonPercAlignL_.process(rawL);
                (void)nonPercAlignR_.process(rawR);
                (void)splitL_.push(rawL);
                (void)splitR_.push(rawR);
            }
            if (barkErr_.processSample(0.0f, 0.0f))
                for (auto& x : barkHeadroomDb_)
                    x = 36.0f;
            shaveInEnv_ *= (1.0 - shaveEnvRelCoef_);
            shaveOutEnv_ *= (1.0 - shaveEnvRelCoef_);
            shaveDb_ *= (1.0 - shaveRelCoef_);
            left = dryL;
            right = dryR;
            return;
        }
        if (wasBypassed_ || cfg_.mode != lastMode_ || cfg_.oversample != lastOversample_) {
            // As Mix leaves 0, it waits until the emptied shaper plays.
            if (now_.mix == 0.0)
                mixWait_ = cfg_.precisionMode ? law::kClipLookaheadDelay : 0;
            resetShaperState();
            wasBypassed_ = false;
            lastMode_ = cfg_.mode;
            lastOversample_ = cfg_.oversample;
        }

        if (gliding_)
            glide();

        double wetL = rawL;
        double wetR = rawR;

        if (cfg_.precisionMode) {
            // One latency across every clip mode.
            if (cfg_.mode == ClipMode::perceptual) {
                (void)nonPercAlignL_.process(rawL);
                (void)nonPercAlignR_.process(rawR);
                processPerceptualPrecision(rawL, rawR, wetL, wetR);
            } else {
                (void)splitL_.push(rawL);
                (void)splitR_.push(rawR);
                const double alignedL = nonPercAlignL_.process(rawL);
                const double alignedR = nonPercAlignR_.process(rawR);
                processShaperOversampled(alignedL * now_.drive, alignedR * now_.drive, cfg_.mode, wetL, wetR);
            }
        } else {
            // Direct (0-sample) path.
            if (cfg_.mode == ClipMode::perceptual) {
                processPerceptualDirect(regL, regR, wetL, wetR);
            } else {
                wetL = law::evalClipTransferLinear(rawL, cfg_.mode, now_.drive, now_.thresh, invThresh_, now_.knee);
                wetR = law::evalClipTransferLinear(rawR, cfg_.mode, now_.drive, now_.thresh, invThresh_, now_.knee);
                if (cfg_.mode == ClipMode::warm) {
                    wetL = dcL_.process(wetL);
                    wetR = dcR_.process(wetR);
                }
            }
        }

        // Optional tonal shaping of clipped output.
        if (now_.tilt.highGain != 1.0) {
            wetL = tiltL_.process(now_.tilt, wetL);
            wetR = tiltR_.process(now_.tilt, wetR);
        }

        // Measure clipping residual relative to driven linear dry for live 24-band Bark headroom meter.
        const double linL = dryL * now_.drive;
        const double linR = dryR * now_.drive;
        const double errL = wetL - linL;
        const double errR = wetR - linR;
        if (barkErr_.processSample(static_cast<float>(errL), static_cast<float>(errR)))
            refreshBarkHeadroom();

        const double inPk = std::max(std::abs(linL), std::abs(linR));
        const double outPk = std::max(std::abs(wetL), std::abs(wetR));
        // Compare short peak envelopes instead of sample-by-sample ratios so fractional HIIR phase
        // delay at zero crossings cannot inflate the shave readout.
        shaveInEnv_ = inPk > shaveInEnv_ ? inPk : shaveInEnv_ + shaveEnvRelCoef_ * (inPk - shaveInEnv_);
        shaveOutEnv_ = outPk > shaveOutEnv_ ? outPk : shaveOutEnv_ + shaveEnvRelCoef_ * (outPk - shaveOutEnv_);
        const double instShave = (shaveInEnv_ > now_.thresh * 0.7 && shaveInEnv_ > shaveOutEnv_ + 1.0e-5)
                                     ? std::min(24.0, hba::dsp::gainToDb(shaveInEnv_ / std::max(shaveOutEnv_, 1.0e-4)))
                                     : 0.0;
        shaveDb_ = instShave > shaveDb_ ? instShave : shaveDb_ + shaveRelCoef_ * (instShave - shaveDb_);

        left = dryL + now_.mix * (wetL - dryL);
        right = dryR + now_.mix * (wetR - dryR);
    }

    // Turns the plug-in's own dry as Direct's Perceptual split turns the wet, so that the two add without combing.
    // Left alone while `blended` is false, where nothing but the dry plays.
    void alignDry(double& left, double& right, bool blended) noexcept HBA_NONBLOCKING {
        const bool turns = blended && turnsPhase();
        if (cfg_.precisionMode || (!turns && dryFade_.off()))
            return;
        if (dryFade_.off())
            resetDryAllpasses();
        double turnedL = left;
        double turnedR = right;
        for (std::size_t s = 0; s < 3; ++s) {
            turnedL = dryApL_[s].process(lr4SplitCoefs_[s], turnedL);
            turnedR = dryApR_[s].process(lr4SplitCoefs_[s], turnedR);
        }
        const double turned = dryFade_.step(turns);
        left += turned * (turnedL - left);
        right += turned * (turnedR - right);
    }

    // Precision's delay.
    int precisionDelay() const noexcept HBA_NONBLOCKING { return precisionDelay_; }
    double shaveDb() const noexcept HBA_NONBLOCKING { return shaveDb_; }
    const hba::dsp::BarkMaskingAnalyzer& barkAnalyzer() const noexcept HBA_NONBLOCKING { return barkIn_; }
    const std::array<float, hba::dsp::kBarkCount>& barkHeadroomDb() const noexcept HBA_NONBLOCKING {
        return barkHeadroomDb_;
    }

  private:
    // What a step in these would click with, so each glides over 8 ms.
    struct Gains {
        double drive = 1.0;
        double thresh = 0.89125;
        double mix = 1.0;
        double knee = 0.35;
        law::TiltCoefs tilt{};

        bool operator==(const Gains& o) const noexcept HBA_NONBLOCKING {
            return drive == o.drive && thresh == o.thresh && mix == o.mix && knee == o.knee && tilt.g == o.tilt.g &&
                   tilt.lowGain == o.tilt.lowGain && tilt.highGain == o.tilt.highGain;
        }
    };

    // Whether the clipped sound is in the mix, or on its way in or out of it.
    bool mixed() const noexcept HBA_NONBLOCKING { return to_.mix > 0.0 || now_.mix > 0.0; }

    bool turnsPhase() const noexcept HBA_NONBLOCKING {
        return !cfg_.precisionMode && cfg_.enabled && mixed() && cfg_.mode == ClipMode::perceptual;
    }

    void settle() noexcept HBA_NONBLOCKING {
        now_ = to_;
        invThresh_ = 1.0 / now_.thresh;
        gliding_ = false;
    }

    void glide() noexcept HBA_NONBLOCKING {
        const auto step = [this](double& x, double end) noexcept HBA_NONBLOCKING {
            x += glideCoef_ * (end - x);
            if (std::abs(end - x) < 1.0e-6)
                x = end;
        };
        step(now_.drive, to_.drive);
        step(now_.thresh, to_.thresh);
        step(now_.knee, to_.knee);
        step(now_.tilt.g, to_.tilt.g);
        step(now_.tilt.lowGain, to_.tilt.lowGain);
        step(now_.tilt.highGain, to_.tilt.highGain);
        if (mixWait_ > 0)
            --mixWait_;
        else
            step(now_.mix, to_.mix);
        invThresh_ = 1.0 / now_.thresh;
        gliding_ = !(now_ == to_);
    }

    void resetSplits() noexcept HBA_NONBLOCKING {
        for (auto& s : lr4L_)
            s.reset();
        for (auto& s : lr4R_)
            s.reset();
        for (auto& a : lr4ApL_)
            a.reset();
        for (auto& a : lr4ApR_)
            a.reset();
    }

    void resetDryAllpasses() noexcept HBA_NONBLOCKING {
        for (auto& a : dryApL_)
            a.reset();
        for (auto& a : dryApR_)
            a.reset();
    }

    void refreshBarkRegions() noexcept HBA_NONBLOCKING {
        const auto& m = barkIn_.maskPower();
        // Map the 24 Zwicker critical bands to our 4 linear-phase Bark regions:
        //   Region 0: Bark 0..2  (20..300 Hz)
        //   Region 1: Bark 3..9  (300..1270 Hz)
        //   Region 2: Bark 10..17 (1270..4400 Hz)
        //   Region 3: Bark 18..23 (4400..20000 Hz)
        double r0 = 0.0, r1 = 0.0, r2 = 0.0, r3 = 0.0;
        for (int b = 0; b <= 2; ++b)
            r0 += m[static_cast<std::size_t>(b)];
        for (int b = 3; b <= 9; ++b)
            r1 += m[static_cast<std::size_t>(b)];
        for (int b = 10; b <= 17; ++b)
            r2 += m[static_cast<std::size_t>(b)];
        for (int b = 18; b < hba::dsp::kBarkCount; ++b)
            r3 += m[static_cast<std::size_t>(b)];
        regionMask_[0] = std::max(r0, 1.0e-14);
        regionMask_[1] = std::max(r1, 1.0e-14);
        regionMask_[2] = std::max(r2, 1.0e-14);
        regionMask_[3] = std::max(r3, 1.0e-14);
        refreshRegionMaskPow();
    }

    void refreshRegionMaskPow() noexcept HBA_NONBLOCKING {
        const double expo = std::max(0.0, cachedMaskExpo_);
        for (std::size_t r = 0; r < 4; ++r)
            regionMaskPow_[r] = std::pow(regionMask_[r], expo) + 1.0e-12;
    }

    void refreshBarkHeadroom() noexcept HBA_NONBLOCKING {
        const auto& mIn = barkIn_.maskPower();
        const auto& ath = barkIn_.athPower();
        const auto& dist = barkErr_.bandPower();
        const double gainSq = now_.drive * now_.drive;
        for (int b = 0; b < hba::dsp::kBarkCount; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double thresh = std::max(mIn[ub] * gainSq, ath[ub]);
            const double ratio = thresh / std::max(dist[ub], 1.0e-18);
            // Positive dB = distortion stays cleanly below the masking threshold; negative = audible over.
            barkHeadroomDb_[ub] = static_cast<float>(std::clamp(10.0 * std::log10(ratio), -24.0, 36.0));
        }
    }

    void processPerceptualPrecision(double rawL, double rawR, double& outL, double& outR) noexcept HBA_NONBLOCKING {
        // 1) Linear-phase 4-region Bark split.
        const double cL = splitL_.push(rawL);
        const double cR = splitR_.push(rawR);
        const std::array<double, 3> lpL{splitL_.low(lowKernel_), splitL_.sinc(sincKernel_[0]),
                                        splitL_.sinc(sincKernel_[1])};
        const std::array<double, 3> lpR{splitR_.low(lowKernel_), splitR_.sinc(sincKernel_[0]),
                                        splitR_.sinc(sincKernel_[1])};

        std::array<double, 4> regL{lpL[0] * now_.drive, (lpL[1] - lpL[0]) * now_.drive, (lpL[2] - lpL[1]) * now_.drive,
                                   (cL - lpL[2]) * now_.drive};
        std::array<double, 4> regR{lpR[0] * now_.drive, (lpR[1] - lpR[0]) * now_.drive, (lpR[2] - lpR[1]) * now_.drive,
                                   (cR - lpR[2]) * now_.drive};

        // 2) Allocate any broadband peak overshoot across the 4 Bark regions strictly in proportion
        //    to each region's simultaneous masking capacity (leaving exposed quiet bands untouched).
        const double sumL = regL[0] + regL[1] + regL[2] + regL[3];
        const double sumR = regR[0] + regR[1] + regR[2] + regR[3];
        const double maskAmt = std::clamp(cfg_.masking01, 0.0, 1.0);
        const double targetCeil = now_.thresh;

        std::array<double, 4> req{1.0, 1.0, 1.0, 1.0};
        const auto allocateChannel = [&](double sum, const std::array<double, 4>& reg) noexcept HBA_NONBLOCKING {
            const double aSum = std::abs(sum);
            if (aSum <= targetCeil || maskAmt <= 1.0e-5)
                return;
            const double overshoot = (aSum - targetCeil) * maskAmt;
            const double sgn = sum >= 0.0 ? 1.0 : -1.0;
            std::array<double, 4> weights{};
            double wSum = 0.0;
            for (std::size_t r = 0; r < 4; ++r) {
                const double contrib = std::max(0.0, sgn * reg[r]);
                weights[r] = contrib * regionMaskPow_[r];
                wSum += weights[r];
            }
            if (wSum <= 1.0e-15)
                return;
            for (std::size_t r = 0; r < 4; ++r) {
                if (weights[r] <= 0.0)
                    continue;
                const double contrib = sgn * reg[r];
                const double cut = overshoot * (weights[r] / wSum);
                const double g = std::clamp((contrib - cut) / std::max(contrib, 1.0e-9), 0.12, 1.0);
                req[r] = std::min(req[r], g);
            }
        };
        allocateChannel(sumL, regL);
        allocateChannel(sumR, regR);

        // 3) Signalsmith 27-sample lookahead smooth gain per Bark region (exact 26-sample delay).
        double combL = 0.0;
        double combR = 0.0;
        for (std::size_t r = 0; r < 4; ++r) {
            const double covering = std::min(req[r], bandPrevReq_[r]);
            bandPrevReq_[r] = req[r];
            const double held = bandMin_[r].process(covering);
            bandRel_[r] = held < bandRel_[r] ? held : bandRel_[r] + barkRelCoef_ * (held - bandRel_[r]);

            const auto pos = static_cast<std::size_t>(bandBoxPos_[r]);
            bandBoxSum_[r] += bandRel_[r] - bandBox_[r][pos];
            bandBox_[r][pos] = bandRel_[r];
            bandBoxPos_[r] = (bandBoxPos_[r] + 1 == kLaWindow) ? 0 : bandBoxPos_[r] + 1;
            if (bandBoxPos_[r] == 0) {
                double exact = 0.0;
                for (double v : bandBox_[r])
                    exact += v;
                bandBoxSum_[r] = exact;
            }
            const double gSm = std::clamp(bandBoxSum_[r] / static_cast<double>(kLaWindow), 0.0, 1.0);
            combL += bandDelayL_[r].process(regL[r]) * gSm;
            combR += bandDelayR_[r].process(regR[r]) * gSm;
        }

        // 4) Final 8x/4x/1x HIIR oversampled ADAA2 ceiling catch (exact 6-sample delay).
        processShaperOversampled(combL, combR, ClipMode::perceptual, outL, outR);
    }

    // Direct (0-sample) mode's 4-region LR4 split.
    void splitDirect(double rawL, double rawR, std::array<double, 4>& regL,
                     std::array<double, 4>& regR) noexcept HBA_NONBLOCKING {
        double hi1L = 0.0, hi1R = 0.0, hi2L = 0.0, hi2R = 0.0;
        lr4L_[0].process(lr4SplitCoefs_[0], rawL, regL[0], hi1L);
        lr4R_[0].process(lr4SplitCoefs_[0], rawR, regR[0], hi1R);
        lr4L_[1].process(lr4SplitCoefs_[1], hi1L, regL[1], hi2L);
        lr4R_[1].process(lr4SplitCoefs_[1], hi1R, regR[1], hi2R);
        lr4L_[2].process(lr4SplitCoefs_[2], hi2L, regL[2], regL[3]);
        lr4R_[2].process(lr4SplitCoefs_[2], hi2R, regR[2], regR[3]);
        regL[0] = lr4ApL_[1].process(lr4SplitCoefs_[2], lr4ApL_[0].process(lr4SplitCoefs_[1], regL[0]));
        regR[0] = lr4ApR_[1].process(lr4SplitCoefs_[2], lr4ApR_[0].process(lr4SplitCoefs_[1], regR[0]));
        regL[1] = lr4ApL_[2].process(lr4SplitCoefs_[2], regL[1]);
        regR[1] = lr4ApR_[2].process(lr4SplitCoefs_[2], regR[1]);
    }

    // Bark-weighted fast peak reduction of the four regions.
    void processPerceptualDirect(std::array<double, 4> regL, std::array<double, 4> regR, double& outL,
                                 double& outR) noexcept HBA_NONBLOCKING {
        for (std::size_t r = 0; r < 4; ++r) {
            regL[r] *= now_.drive;
            regR[r] *= now_.drive;
        }

        const double sumL = regL[0] + regL[1] + regL[2] + regL[3];
        const double sumR = regR[0] + regR[1] + regR[2] + regR[3];
        const double maskAmt = std::clamp(cfg_.masking01, 0.0, 1.0);
        std::array<double, 4> req{1.0, 1.0, 1.0, 1.0};

        const auto alloc = [&](double sum, const std::array<double, 4>& reg) noexcept HBA_NONBLOCKING {
            const double aSum = std::abs(sum);
            if (aSum <= now_.thresh || maskAmt <= 1.0e-5)
                return;
            const double ov = (aSum - now_.thresh) * maskAmt;
            const double sgn = sum >= 0.0 ? 1.0 : -1.0;
            std::array<double, 4> w{};
            double wSum = 0.0;
            for (std::size_t r = 0; r < 4; ++r) {
                const double c = std::max(0.0, sgn * reg[r]);
                w[r] = c * regionMaskPow_[r];
                wSum += w[r];
            }
            if (wSum <= 1.0e-15)
                return;
            for (std::size_t r = 0; r < 4; ++r) {
                if (w[r] > 0.0) {
                    const double c = sgn * reg[r];
                    const double g = std::clamp((c - ov * (w[r] / wSum)) / std::max(c, 1.0e-9), 0.12, 1.0);
                    req[r] = std::min(req[r], g);
                }
            }
        };
        alloc(sumL, regL);
        alloc(sumR, regR);

        double combL = 0.0, combR = 0.0;
        for (std::size_t r = 0; r < 4; ++r) {
            directEnv_[r] = req[r] < directEnv_[r] ? req[r] : directEnv_[r] + directRelCoef_ * (req[r] - directEnv_[r]);
            combL += regL[r] * directEnv_[r];
            combR += regR[r] * directEnv_[r];
        }
        const double kPos = 0.96 - 0.30 * now_.knee;
        outL = hba::dsp::softClip(combL * invThresh_, kPos, 1.0) * now_.thresh;
        outR = hba::dsp::softClip(combR * invThresh_, kPos, 1.0) * now_.thresh;
    }

    double shapeSample(double u, ClipMode mode, bool isLeft) noexcept HBA_NONBLOCKING {
        switch (mode) {
        case ClipMode::hard:
            return isLeft ? hardAdaaL_.process(u) : hardAdaaR_.process(u);
        case ClipMode::soft: {
            const double kPos = 0.95 - 0.60 * now_.knee;
            return isLeft ? softAdaaL_.process(u, kPos) : softAdaaR_.process(u, kPos);
        }
        case ClipMode::warm: {
            // Unity-slope C^2 asymmetric ADAA2 blend strictly bounded in (-1, +1) with zero post-ADAA2 clamp.
            const double kPos = 0.72 - 0.32 * now_.knee;
            const double w = 0.35 + 0.55 * now_.knee;
            const double asym = isLeft ? warmAdaaL_.process(u) : warmAdaaR_.process(u);
            const double soft = isLeft ? softAdaaL_.process(u, kPos) : softAdaaR_.process(u, kPos);
            return (1.0 - w) * soft + w * asym;
        }
        case ClipMode::perceptual: {
            const double kPos = 0.96 - 0.30 * now_.knee;
            return isLeft ? percAdaaL_.process(u, kPos) : percAdaaR_.process(u, kPos);
        }
        }
        return u;
    }

    void processShaperOversampled(double inL, double inR, ClipMode mode, double& outL,
                                  double& outR) noexcept HBA_NONBLOCKING {
        const double uL = inL * invThresh_;
        const double uR = inR * invThresh_;

        if (cfg_.oversample == OversampleChoice::x1) {
            const double pL = os1PadL_.process(uL);
            const double pR = os1PadR_.process(uR);
            outL = shapeSample(pL, mode, true) * now_.thresh;
            outR = shapeSample(pR, mode, false) * now_.thresh;
        } else if (cfg_.oversample == OversampleChoice::x4) {
            std::array<float, 8> bufL{};
            std::array<float, 8> bufR{};
            os4L_.up(static_cast<float>(uL), bufL.data());
            os4R_.up(static_cast<float>(uR), bufR.data());
            for (int i = 0; i < 4; ++i) {
                const auto ui = static_cast<std::size_t>(i);
                bufL[ui] = static_cast<float>(shapeSample(static_cast<double>(bufL[ui]), mode, true));
                bufR[ui] = static_cast<float>(shapeSample(static_cast<double>(bufR[ui]), mode, false));
            }
            outL = static_cast<double>(os4L_.down(bufL.data())) * now_.thresh;
            outR = static_cast<double>(os4R_.down(bufR.data())) * now_.thresh;
        } else {
            std::array<float, 8> bufL{};
            std::array<float, 8> bufR{};
            os8L_.up(static_cast<float>(uL), bufL.data());
            os8R_.up(static_cast<float>(uR), bufR.data());
            for (int i = 0; i < 8; ++i) {
                const auto ui = static_cast<std::size_t>(i);
                bufL[ui] = static_cast<float>(shapeSample(static_cast<double>(bufL[ui]), mode, true));
                bufR[ui] = static_cast<float>(shapeSample(static_cast<double>(bufR[ui]), mode, false));
            }
            outL = static_cast<double>(os8L_.down(bufL.data())) * now_.thresh;
            outR = static_cast<double>(os8R_.down(bufR.data())) * now_.thresh;
        }

        if (mode == ClipMode::warm) {
            outL = dcL_.process(outL);
            outR = dcR_.process(outR);
        }
    }

    double sampleRate_ = 48000.0;
    ClipConfig cfg_{};
    Gains now_{}; // what plays
    Gains to_{};  // where the controls stand
    double invThresh_ = 1.12202;
    double glideCoef_ = 0.0026;
    int mixWait_ = 0;
    bool gliding_ = false;
    bool configured_ = false; // since a reset

    hba::dsp::BarkMaskingAnalyzer barkIn_{};
    hba::dsp::BarkMaskingAnalyzer barkErr_{};
    std::array<double, 4> regionMask_{1.0e-6, 1.0e-6, 1.0e-6, 1.0e-6};
    std::array<float, hba::dsp::kBarkCount> barkHeadroomDb_{};

    static constexpr int kMaxSplitDelay = law::clipSplitDelay(law::kMaxSplitRate);
    using SplitLine = detail::LinearSplitLine<law::kClipLowMaxHalf, law::kClipSincMaxHalf, kMaxSplitDelay>;
    detail::RingKernel<law::kClipLowMaxHalf> lowKernel_{};
    std::array<detail::RingKernel<law::kClipSincMaxHalf>, 2> sincKernel_{};
    SplitLine splitL_{};
    SplitLine splitR_{};
    static constexpr int kMaxPrecisionDelay = kMaxSplitDelay + law::kClipLookaheadDelay;
    int precisionDelay_ = 0;

    std::array<hba::dsp::SvfCoefs, 3> lr4SplitCoefs_{};
    std::array<hba::dsp::Lr4Split, 3> lr4L_{};
    std::array<hba::dsp::Lr4Split, 3> lr4R_{};
    std::array<hba::dsp::Lr4Allpass, 3> lr4ApL_{};
    std::array<hba::dsp::Lr4Allpass, 3> lr4ApR_{};
    PathFade splitFade_{};
    std::array<hba::dsp::Lr4Allpass, 3> dryApL_{};
    std::array<hba::dsp::Lr4Allpass, 3> dryApR_{};
    PathFade dryFade_{};

    std::array<detail::FixedDelay<kLaDelay>, 4> bandDelayL_{};
    std::array<detail::FixedDelay<kLaDelay>, 4> bandDelayR_{};
    std::array<detail::FixedMovingMin<kLaWindow>, 4> bandMin_{};
    std::array<std::array<double, kLaWindow>, 4> bandBox_{};
    std::array<double, 4> bandBoxSum_{};
    std::array<int, 4> bandBoxPos_{};
    std::array<double, 4> bandRel_{};
    std::array<double, 4> bandPrevReq_{};
    std::array<double, 4> directEnv_{};
    double barkRelCoef_ = 0.02;
    double directRelCoef_ = 0.01;

    hba::dsp::Oversampler os8L_{};
    hba::dsp::Oversampler os8R_{};
    hba::dsp::Oversampler os4L_{};
    hba::dsp::Oversampler os4R_{};
    hba::dsp::Adaa2<hba::dsp::HardClipShaper> hardAdaaL_{};
    hba::dsp::Adaa2<hba::dsp::HardClipShaper> hardAdaaR_{};
    detail::RuntimeSoftClipAdaa2 softAdaaL_{};
    detail::RuntimeSoftClipAdaa2 softAdaaR_{};
    hba::dsp::Adaa2<hba::dsp::AsymLightShaper> warmAdaaL_{};
    hba::dsp::Adaa2<hba::dsp::AsymLightShaper> warmAdaaR_{};
    detail::RuntimeSoftClipAdaa2 percAdaaL_{};
    detail::RuntimeSoftClipAdaa2 percAdaaR_{};

    hba::dsp::DcBlocker dcL_{};
    hba::dsp::DcBlocker dcR_{};
    law::TiltState tiltL_{};
    law::TiltState tiltR_{};

    void resetShaperState() noexcept HBA_NONBLOCKING {
        os8L_.reset();
        os8R_.reset();
        os4L_.reset();
        os4R_.reset();
        hardAdaaL_.reset();
        hardAdaaR_.reset();
        softAdaaL_.reset();
        softAdaaR_.reset();
        warmAdaaL_.reset();
        warmAdaaR_.reset();
        percAdaaL_.reset();
        percAdaaR_.reset();
        os1PadL_.reset();
        os1PadR_.reset();
        dcL_.reset();
        dcR_.reset();
        tiltL_.reset();
        tiltR_.reset();
        for (int r = 0; r < 4; ++r) {
            const auto ur = static_cast<std::size_t>(r);
            bandDelayL_[ur].reset();
            bandDelayR_[ur].reset();
            bandMin_[ur].reset();
            for (auto& x : bandBox_[ur])
                x = 1.0;
            bandBoxSum_[ur] = static_cast<double>(kLaWindow);
            bandBoxPos_[ur] = 0;
            bandRel_[ur] = 1.0;
            bandPrevReq_[ur] = 1.0;
            directEnv_[ur] = 1.0;
        }
    }

    detail::FixedDelay<kMaxPrecisionDelay> dryAlignL_{};
    detail::FixedDelay<kMaxPrecisionDelay> dryAlignR_{};
    detail::FixedDelay<kMaxPrecisionDelay - kOsDelay> nonPercAlignL_{};
    detail::FixedDelay<kMaxPrecisionDelay - kOsDelay> nonPercAlignR_{};
    detail::FixedDelay<kOsDelay> os1PadL_{};
    detail::FixedDelay<kOsDelay> os1PadR_{};
    bool wasBypassed_ = false;
    ClipMode lastMode_ = ClipMode::perceptual;
    OversampleChoice lastOversample_ = OversampleChoice::x8;

    double shaveDb_ = 0.0;
    double shaveRelCoef_ = 0.0005;
    double shaveEnvRelCoef_ = 0.0025;
    double shaveInEnv_ = 0.0;
    double shaveOutEnv_ = 0.0;
    std::array<double, 4> regionMaskPow_{1.0, 1.0, 1.0, 1.0};
    double cachedMaskExpo_ = -1.0;
};

} // namespace cr
