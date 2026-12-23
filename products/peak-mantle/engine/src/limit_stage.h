// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Stage 4: 4x Inter-Sample Peak Lookahead Safety Limiter.
//   - Precision mode: EXACT 64-sample latency (TruePeakDetector::kDelay = 28 + lookahead 37 - 1 = 64).
//     Uses independent L/R 4x Kaiser-sinc peak detectors so Stereo Link (0..100%) works smoothly while
//     guaranteeing strict <= ceiling inter-sample peak integrity across 44.1..192 kHz, plus dual-stage
//     program-dependent Auto-Release to keep sustained masters pump-free.
//   - Direct mode: 0-sample latency instant-attack safety ceiling limiter.
#pragma once

#include "clip_stage.h"
#include "cr/crest.h"
#include "fixed_delay.h"

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace cr {

struct LimitConfig {
    bool enabled = true;
    bool precisionMode = true;
    double ceilingDb = -0.3;
    double releaseMs = 65.0;
    double link01 = 1.0;
    bool autoRelease = true;
};

class LimitStage {
  public:
    static constexpr int kLookahead = law::kLimiterLookaheadSamples;                            // 37
    static constexpr int kPrecisionDelay = kLookahead - 1 + hba::dsp::TruePeakDetector::kDelay; // 64
    static_assert(kPrecisionDelay == law::kLimiterDelay, "Precision's latency counts Stage 4's lookahead");
    static constexpr double kMarginDb = 0.08;

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        delayL_.setDelay(kPrecisionDelay);
        delayR_.setDelay(kPrecisionDelay);
        holdL_.prepare(kLookahead);
        holdR_.prepare(kLookahead);
        autoSlowAtt_ = hba::dsp::onePoleCoef(0.045, 1.0 / sampleRate_);
        autoSlowRel_ = hba::dsp::onePoleCoef(0.350, 1.0 / sampleRate_);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        detL_.reset();
        detR_.reset();
        delayL_.reset();
        delayR_.reset();
        holdL_.reset();
        holdR_.reset();
        for (int ch = 0; ch < 2; ++ch) {
            const auto c = static_cast<std::size_t>(ch);
            for (auto& x : box_[c])
                x = 1.0;
            boxSum_[c] = static_cast<double>(kLookahead);
            boxPos_[c] = 0;
            rel_[c] = 1.0;
            prevReq_[c] = 1.0;
            directRel_[c] = 1.0;
            directPrev1_[c] = 0.0;
            directPrev2_[c] = 0.0;
            directPrev3_[c] = 0.0;
        }
        sustainedGr_ = 0.0;
        lastMinGain_ = 1.0;
        blockMinGain_ = 1.0;
        wasBypassed_ = false;
    }

    void beginBlock() noexcept HBA_NONBLOCKING { blockMinGain_ = 1.0; }

    void updateConfig(const LimitConfig& cfg) noexcept HBA_NONBLOCKING {
        cfg_ = cfg;
        ceilingLin_ = hba::dsp::dbToGain(std::clamp(cfg.ceilingDb, -12.0, 0.0));
        targetLin_ = ceilingLin_ * marginGain_;
        const double relSec = std::clamp(cfg.releaseMs, 10.0, 500.0) * 0.001;
        fastRelCoef_ = hba::dsp::onePoleCoef(relSec, 1.0 / sampleRate_);
        slowRelCoef_ = hba::dsp::onePoleCoef(std::min(0.85, relSec * 3.8), 1.0 / sampleRate_);
    }

    void process(double& left, double& right) noexcept HBA_NONBLOCKING {
        const double inL = std::isfinite(left) ? left : 0.0;
        const double inR = std::isfinite(right) ? right : 0.0;

        if (cfg_.precisionMode) {
            const double pkL = detL_.processMono(inL);
            const double pkR = detR_.processMono(inR);
            const double dL = delayL_.process(inL);
            const double dR = delayR_.process(inR);

            if (!cfg_.enabled) {
                if (!wasBypassed_) {
                    resetGainState();
                    wasBypassed_ = true;
                }
                lastMinGain_ = 1.0;
                left = dL;
                right = dR;
                return;
            }
            wasBypassed_ = false;

            const double reqL = pkL > targetLin_ ? targetLin_ / pkL : 1.0;
            const double reqR = pkR > targetLin_ ? targetLin_ / pkR : 1.0;
            const double linkedReq = std::min(reqL, reqR);
            const double link = std::clamp(cfg_.link01, 0.0, 1.0);
            // Guarantee <= targetLin_ on BOTH channels for any Stereo Link in 0..1:
            // link=1 uses min(reqL, reqR); link=0 uses independent reqL/reqR (both <= target/pk!).
            const double effL = reqL + link * (linkedReq - reqL);
            const double effR = reqR + link * (linkedReq - reqR);

            const double instGr = 1.0 - std::min(effL, effR);
            const double autoCoef = instGr > sustainedGr_ ? autoSlowAtt_ : autoSlowRel_;
            sustainedGr_ += autoCoef * (instGr - sustainedGr_);
            const double relCoef = cfg_.autoRelease ? fastRelCoef_ + std::clamp(sustainedGr_ * 2.2, 0.0, 1.0) *
                                                                         (slowRelCoef_ - fastRelCoef_)
                                                    : fastRelCoef_;

            const double gL = advanceChannel(0, effL, relCoef);
            const double gR = advanceChannel(1, effR, relCoef);

            left = dL * gL;
            right = dR * gR;
            lastMinGain_ = std::min(gL, gR);
            blockMinGain_ = std::min(blockMinGain_, lastMinGain_);
            return;
        }

        // Direct (0-sample) mode: instant-attack peak catch with causal 3-point inter-sample
        // peak guard (zero latency; catches flat-topped ISP overshoot while staying transparent on tones).
        if (!cfg_.enabled) {
            if (!wasBypassed_) {
                resetGainState();
                wasBypassed_ = true;
            }
            lastMinGain_ = 1.0;
            directPrev3_[0] = directPrev2_[0];
            directPrev2_[0] = directPrev1_[0];
            directPrev1_[0] = inL;
            directPrev3_[1] = directPrev2_[1];
            directPrev2_[1] = directPrev1_[1];
            directPrev1_[1] = inR;
            left = inL;
            right = inR;
            return;
        }
        wasBypassed_ = false;
        const auto causalIsp = [](double x0, double y1, double y2, double y3) noexcept HBA_NONBLOCKING {
            const double mQuad = std::abs(0.375 * x0 + 0.75 * y1 - 0.125 * y2);
            const double curv = std::abs(x0 - 2.0 * y1 + y2);
            const double mSinc = std::abs(0.5 * x0 + 0.5625 * y1 - 0.0625 * y2) + 0.24 * curv;
            const double mBack = std::abs(0.625 * (y1 + y2) - 0.125 * (x0 + y3));
            const double mSlew = std::abs(0.625 * (x0 - y1));
            return std::max(std::abs(x0), std::max(std::max(mQuad, mSinc), std::max(mBack, mSlew)));
        };
        const double aL = causalIsp(inL, directPrev1_[0], directPrev2_[0], directPrev3_[0]);
        const double aR = causalIsp(inR, directPrev1_[1], directPrev2_[1], directPrev3_[1]);
        const double reqL = aL > targetLin_ ? targetLin_ / aL : 1.0;
        const double reqR = aR > targetLin_ ? targetLin_ / aR : 1.0;
        const double linked = std::min(reqL, reqR);
        const double link = std::clamp(cfg_.link01, 0.0, 1.0);
        const double effL = reqL + link * (linked - reqL);
        const double effR = reqR + link * (linked - reqR);

        const double instGr = 1.0 - std::min(effL, effR);
        const double autoCoef = instGr > sustainedGr_ ? autoSlowAtt_ : autoSlowRel_;
        sustainedGr_ += autoCoef * (instGr - sustainedGr_);
        const double relCoef =
            cfg_.autoRelease ? fastRelCoef_ + std::clamp(sustainedGr_ * 2.2, 0.0, 1.0) * (slowRelCoef_ - fastRelCoef_)
                             : fastRelCoef_;

        directRel_[0] = effL < directRel_[0] ? effL : directRel_[0] + relCoef * (effL - directRel_[0]);
        directRel_[1] = effR < directRel_[1] ? effR : directRel_[1] + relCoef * (effR - directRel_[1]);

        const double outL = std::clamp(inL * directRel_[0], -targetLin_, targetLin_);
        const double outR = std::clamp(inR * directRel_[1], -targetLin_, targetLin_);
        directPrev3_[0] = directPrev2_[0];
        directPrev2_[0] = directPrev1_[0];
        directPrev1_[0] = outL;
        directPrev3_[1] = directPrev2_[1];
        directPrev2_[1] = directPrev1_[1];
        directPrev1_[1] = outR;
        left = outL;
        right = outR;
        lastMinGain_ = std::min(directRel_[0], directRel_[1]);
        blockMinGain_ = std::min(blockMinGain_, lastMinGain_);
    }

    double gainReductionDb() const noexcept HBA_NONBLOCKING {
        return lastMinGain_ < 1.0 ? -hba::dsp::gainToDb(std::max(lastMinGain_, 1.0e-6)) : 0.0;
    }
    double blockGainReductionDb() const noexcept HBA_NONBLOCKING {
        return blockMinGain_ < 1.0 ? -hba::dsp::gainToDb(std::max(blockMinGain_, 1.0e-6)) : 0.0;
    }

  private:
    double advanceChannel(std::size_t ch, double required, double relCoef) noexcept HBA_NONBLOCKING {
        const double covering = std::min(required, prevReq_[ch]);
        prevReq_[ch] = required;
        const double held = (ch == 0) ? holdL_.process(covering) : holdR_.process(covering);
        rel_[ch] = held < rel_[ch] ? held : rel_[ch] + relCoef * (held - rel_[ch]);

        const auto pos = static_cast<std::size_t>(boxPos_[ch]);
        boxSum_[ch] += rel_[ch] - box_[ch][pos];
        box_[ch][pos] = rel_[ch];
        boxPos_[ch] = (boxPos_[ch] + 1 == kLookahead) ? 0 : boxPos_[ch] + 1;
        if (boxPos_[ch] == 0) {
            double exact = 0.0;
            for (double v : box_[ch])
                exact += v;
            boxSum_[ch] = exact;
        }
        return std::clamp(boxSum_[ch] / static_cast<double>(kLookahead), 0.0, 1.0);
    }

    double sampleRate_ = 48000.0;
    LimitConfig cfg_{};
    double marginGain_ = hba::dsp::dbToGain(-kMarginDb);
    double ceilingLin_ = hba::dsp::dbToGain(-0.3);
    double targetLin_ = hba::dsp::dbToGain(-0.38);

    hba::dsp::TruePeakDetector detL_{};
    hba::dsp::TruePeakDetector detR_{};
    detail::FixedDelay<kPrecisionDelay> delayL_{};
    detail::FixedDelay<kPrecisionDelay> delayR_{};
    detail::FixedMovingMin<kLookahead> holdL_{};
    detail::FixedMovingMin<kLookahead> holdR_{};

    std::array<std::array<double, kLookahead>, 2> box_{};
    std::array<double, 2> boxSum_{};
    std::array<int, 2> boxPos_{};
    std::array<double, 2> rel_{1.0, 1.0};
    std::array<double, 2> prevReq_{1.0, 1.0};
    std::array<double, 2> directRel_{1.0, 1.0};
    std::array<double, 2> directPrev1_{0.0, 0.0};
    std::array<double, 2> directPrev2_{0.0, 0.0};
    std::array<double, 2> directPrev3_{0.0, 0.0};

    void resetGainState() noexcept HBA_NONBLOCKING {
        holdL_.reset();
        holdR_.reset();
        for (int ch = 0; ch < 2; ++ch) {
            const auto c = static_cast<std::size_t>(ch);
            for (auto& x : box_[c])
                x = 1.0;
            boxSum_[c] = static_cast<double>(kLookahead);
            boxPos_[c] = 0;
            rel_[c] = 1.0;
            prevReq_[c] = 1.0;
            directRel_[c] = 1.0;
        }
        sustainedGr_ = 0.0;
    }

    double fastRelCoef_ = 0.0005;
    double slowRelCoef_ = 0.0001;
    double autoSlowAtt_ = 0.0005;
    double autoSlowRel_ = 0.00006;
    double sustainedGr_ = 0.0;
    double lastMinGain_ = 1.0;
    double blockMinGain_ = 1.0;
    bool wasBypassed_ = false;
};

} // namespace cr
