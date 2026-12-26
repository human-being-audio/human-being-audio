// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Stage 2: Phase-Coherent 3-Band Upward-Downward OTT.
//   - Direct mode (0 samples): LR4 phase-matched unity-sum crossover (ThreeBandSplit) with clean
//     bypass when Depth == 0 and static band gains == 0 dB so 0% Depth nulls to < -140 dB.
//   - Precision mode (law::ottSplitDelay): linear-phase 3-band split whose bands sum algebraically to
//     the delayed input (< -140 dB unity null at 0% Depth at every crossover).
#pragma once

#include "cr/crest.h"
#include "linear_split.h"
#include "path_fade.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace cr {

struct OttConfig {
    bool linearPhase = true;
    double depth = 0.0;
    double timeScale = 1.0;
    double tiltDb = 0.0;
    double lowXoverHz = 160.0;
    double highXoverHz = 2600.0;
    double attackMs = 8.0;
    double releaseMs = 120.0;
    double downRatio = 4.0;
    double upRatio = 3.0;
    std::array<double, 3> bandGainDb{0.0, 0.0, 0.0};
    std::array<double, 3> downThreshDb{-18.0, -18.0, -18.0};
    std::array<double, 3> upThreshDb{-38.0, -38.0, -38.0};
};

class OttStage {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        lastLoHz_ = -1.0;
        lastHiHz_ = -1.0;
        lastFirLoHz_ = -1.0;
        lastFirHiHz_ = -1.0;
        lowHalf_ = law::lowSplitHalf(law::kLowXoverMinHz, sampleRate_);
        highHalf_ = law::ottHighHalf(sampleRate_);
        splitL_.prepare(sampleRate_, lowHalf_, highHalf_);
        splitR_.prepare(sampleRate_, lowHalf_, highHalf_);
        law::designSplitWindow(highWindow_, highHalf_);
        kernelSteps_ = std::max(1, static_cast<int>(kKernelSeconds * sampleRate_));
        kernelsPlayed_ = false;
        updateFilters(160.0, 2600.0, true);
        splitFade_.prepare(sampleRate_);
        dryFade_.prepare(sampleRate_);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        lr4L_.reset();
        lr4R_.reset();
        splitFade_.reset();
        kernelFade_.snap(1.0);
        kernelsPlayed_ = false;
        for (auto& a : dryApL_)
            a.reset();
        for (auto& a : dryApR_)
            a.reset();
        dryFade_.reset();
        turnsPhase_ = false;
        splitL_.reset();
        splitR_.reset();
        for (auto& x : envSq_)
            x = 0.0;
        for (auto& x : dynGainDb_)
            x = 0.0;
        for (auto& x : staticGainDb_)
            x = 0.0;
        for (auto& x : gainDb_)
            x = 0.0;
        for (auto& x : bandDb_)
            x = -90.0;
    }

    void updateConfig(const OttConfig& cfg) noexcept HBA_NONBLOCKING {
        cfg_ = cfg;
        const auto [lo, hi] = law::clampCrossovers(cfg.lowXoverHz, cfg.highXoverHz, sampleRate_);
        updateFilters(lo, hi, cfg.linearPhase);

        const double dt = 1.0 / sampleRate_;
        staticSmoothCoef_ = hba::dsp::onePoleCoef(0.008, dt);
        const double tScale = std::clamp(cfg.timeScale, 0.10, 4.0);
        const double baseAtt = std::clamp(cfg.attackMs, 0.5, 60.0) * 0.001 * tScale;
        const double baseRel = std::clamp(cfg.releaseMs, 15.0, 500.0) * 0.001 * tScale;

        // Band-scaled log-domain gain ballistics (Giannoulis/Massberg/Reiss JAES 2012):
        // Symmetric RMS energy detector gives zero peak-riding bias, while attack/release operate
        // cleanly on the dB gain computer.
        constexpr std::array<double, 3> kBandTimeMul{1.35, 1.0, 0.72};
        constexpr std::array<double, 3> kBandRmsSec{0.012, 0.005, 0.003};
        for (std::size_t b = 0; b < 3; ++b) {
            rmsCoef_[b] = hba::dsp::onePoleCoef(kBandRmsSec[b], dt);
            attCoef_[b] = hba::dsp::onePoleCoef(baseAtt * kBandTimeMul[b], dt);
            relCoef_[b] = hba::dsp::onePoleCoef(baseRel * kBandTimeMul[b], dt);
        }
    }

    void process(double& left, double& right) noexcept HBA_NONBLOCKING {
        const bool cfgUnity = cfg_.depth <= 1.0e-6 && std::abs(cfg_.tiltDb) <= 1.0e-6 &&
                              std::abs(cfg_.bandGainDb[0]) <= 1.0e-6 && std::abs(cfg_.bandGainDb[1]) <= 1.0e-6 &&
                              std::abs(cfg_.bandGainDb[2]) <= 1.0e-6;
        const bool gainSettled = std::abs(dynGainDb_[0]) <= 1.0e-4 && std::abs(dynGainDb_[1]) <= 1.0e-4 &&
                                 std::abs(dynGainDb_[2]) <= 1.0e-4 && std::abs(staticGainDb_[0]) <= 1.0e-4 &&
                                 std::abs(staticGainDb_[1]) <= 1.0e-4 && std::abs(staticGainDb_[2]) <= 1.0e-4;
        const bool isUnity = cfgUnity && gainSettled;

        std::array<double, 3> bandL{};
        std::array<double, 3> bandR{};
        double split = 1.0;

        if (cfg_.linearPhase) {
            const double centerL = splitL_.push(left);
            const double centerR = splitR_.push(right);
            const double fresh = kernelFade_.next();
            kernelsPlayed_ = true;

            if (isUnity) {
                const double lvl = 0.5 * (centerL * centerL + centerR * centerR);
                for (std::size_t b = 0; b < 3; ++b) {
                    envSq_[b] += rmsCoef_[b] * (lvl * 0.333333333333 - envSq_[b]);
                    dynGainDb_[b] = 0.0;
                    staticGainDb_[b] = 0.0;
                    gainDb_[b] = 0.0;
                }
                left = centerL;
                right = centerR;
                return;
            }

            const auto& now = kernels_[kernel_];
            double loL = splitL_.low(now.low);
            double loR = splitR_.low(now.low);
            double loMidL = splitL_.sinc(now.high);
            double loMidR = splitR_.sinc(now.high);
            if (fresh < 1.0) {
                const auto& before = kernels_[1 - kernel_];
                const auto from = [fresh](double was, double is) noexcept HBA_NONBLOCKING {
                    return was + fresh * (is - was);
                };
                loL = from(splitL_.low(before.low), loL);
                loR = from(splitR_.low(before.low), loR);
                loMidL = from(splitL_.sinc(before.high), loMidL);
                loMidR = from(splitR_.sinc(before.high), loMidR);
            }

            bandL[0] = loL;
            bandR[0] = loR;
            bandL[1] = loMidL - loL;
            bandR[1] = loMidR - loR;
            bandL[2] = centerL - loMidL;
            bandR[2] = centerR - loMidR;
        } else {
            // Direct (0-sample) mode: LR4 phase-matched unity-sum crossover.
            lr4L_.process(cLo_, cHi_, left, bandL[0], bandL[1], bandL[2]);
            lr4R_.process(cLo_, cHi_, right, bandR[0], bandR[1], bandR[2]);
            turnsPhase_ = !isUnity;
            split = splitFade_.step(turnsPhase_);

            if (isUnity) {
                for (std::size_t b = 0; b < 3; ++b) {
                    const double p = 0.5 * (bandL[b] * bandL[b] + bandR[b] * bandR[b]);
                    envSq_[b] += rmsCoef_[b] * (p - envSq_[b]);
                    dynGainDb_[b] = 0.0;
                    staticGainDb_[b] = 0.0;
                    gainDb_[b] = 0.0;
                }
                // Exact dry bypass at resting 0% Depth & 0 dB gains so Direct mode also nulls to < -140 dB. The
                // bands sum to the input with its phase turned, so they fade out of it.
                left += split * (bandL[0] + bandL[1] + bandL[2] - left);
                right += split * (bandR[0] + bandR[1] + bandR[2] - right);
                return;
            }
        }

        double outL = 0.0;
        double outR = 0.0;
        for (int b = 0; b < 3; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            // Symmetric stereo-linked RMS detector (exact 0.00 dB bias on steady tones).
            const double p = 0.5 * (bandL[ub] * bandL[ub] + bandR[ub] * bandR[ub]);
            envSq_[ub] += rmsCoef_[ub] * (p - envSq_[ub]);

            // Convert mean-square power to AES17 sine-peak-equivalent dBFS (+3.01 dB offset so a
            // 0 dBFS sine reads 0.0 dBFS at the threshold).
            const double levelDb = envSq_[ub] > 1.0e-12 ? 10.0 * std::log10(2.0 * envSq_[ub]) : -120.0;
            bandDb_[ub] = std::max(levelDb, -90.0);

            // Smooth dynamic compression/expansion independently from static band gain + tilt so
            // attack/release polarity never inverts when static makeup opposes dynamic GR.
            const double dynTargetDb = law::ottBandGainDb(levelDb, cfg_.downThreshDb[ub], cfg_.downRatio,
                                                          cfg_.upThreshDb[ub], cfg_.upRatio, cfg_.depth, 0.0, 0.0, b);
            const double staticTargetDb = std::clamp(cfg_.bandGainDb[ub], -12.0, 12.0) +
                                          (b == 0 ? -0.5 * cfg_.tiltDb : (b == 2 ? 0.5 * cfg_.tiltDb : 0.0));
            const double gCoef = std::abs(dynTargetDb) > std::abs(dynGainDb_[ub]) ? attCoef_[ub] : relCoef_[ub];
            dynGainDb_[ub] += gCoef * (dynTargetDb - dynGainDb_[ub]);
            staticGainDb_[ub] += staticSmoothCoef_ * (staticTargetDb - staticGainDb_[ub]);
            gainDb_[ub] = dynGainDb_[ub] + staticGainDb_[ub];
            const double gLin = hba::dsp::dbToGain(gainDb_[ub]);

            outL += bandL[ub] * gLin;
            outR += bandR[ub] * gLin;
        }

        left = split < 1.0 ? left + split * (outL - left) : outL;
        right = split < 1.0 ? right + split * (outR - right) : outR;
    }

    // Turns the plug-in's own dry as Direct's bands turn the wet, so that the two add without combing. Left alone while
    // `blended` is false, where nothing but the dry plays.
    void alignDry(double& left, double& right, bool blended) noexcept HBA_NONBLOCKING {
        if (cfg_.linearPhase)
            return;
        const double turnedL = dryApL_[1].process(cHi_, dryApL_[0].process(cLo_, left));
        const double turnedR = dryApR_[1].process(cHi_, dryApR_[0].process(cLo_, right));
        const double turned = dryFade_.step(blended && turnsPhase_);
        left += turned * (turnedL - left);
        right += turned * (turnedR - right);
    }

    void refreshBandDb() noexcept HBA_NONBLOCKING {
        for (std::size_t b = 0; b < 3; ++b)
            bandDb_[b] = envSq_[b] > 1.0e-12 ? std::max(10.0 * std::log10(2.0 * envSq_[b]), -90.0) : -90.0;
    }
    const std::array<double, 3>& bandDb() const noexcept HBA_NONBLOCKING { return bandDb_; }
    const std::array<double, 3>& gainDb() const noexcept HBA_NONBLOCKING { return gainDb_; }

  private:
    void updateFilters(double loHz, double hiHz, bool linearPhase) noexcept HBA_NONBLOCKING {
        if (std::abs(loHz - lastLoHz_) >= 0.05 || std::abs(hiHz - lastHiHz_) >= 0.05) {
            lastLoHz_ = loHz;
            lastHiHz_ = hiHz;
            cLo_ = hba::dsp::butterworth(loHz, sampleRate_);
            cHi_ = hba::dsp::butterworth(hiHz, sampleRate_);
        }
        // A corner that keeps moving is taken up again as each fade ends, so its kernels follow it in straight lines.
        const bool fading = kernelFade_.remaining > 0;
        if (linearPhase && !fading &&
            (std::abs(loHz - lastFirLoHz_) >= 0.05 || std::abs(hiHz - lastFirHiHz_) >= 0.05)) {
            lastFirLoHz_ = loHz;
            lastFirHiHz_ = hiHz;
            law::designLowSplit(lowTaps_, loHz, law::kLowXoverMinHz, sampleRate_);
            law::designSincSplit(highTaps_, highWindow_, hiHz, sampleRate_);
            if (kernelsPlayed_) {
                kernel_ = 1 - kernel_;
                kernelFade_.snap(0.0);
                kernelFade_.to(1.0, kernelSteps_);
            }
            auto& next = kernels_[kernel_];
            next.low.set(lowTaps_, lowHalf_, detail::ringLength(lowHalf_));
            next.high.set(highTaps_, highHalf_, detail::ringLength(highHalf_));
        }
    }

    double sampleRate_ = 48000.0;
    double lastLoHz_ = -1.0;
    double lastHiHz_ = -1.0;
    double lastFirLoHz_ = -1.0;
    double lastFirHiHz_ = -1.0;
    OttConfig cfg_{};

    hba::dsp::SvfCoefs cLo_{};
    hba::dsp::SvfCoefs cHi_{};
    hba::dsp::ThreeBandSplit lr4L_{};
    hba::dsp::ThreeBandSplit lr4R_{};
    PathFade splitFade_{};
    bool turnsPhase_ = false;
    std::array<hba::dsp::Lr4Allpass, 2> dryApL_{};
    std::array<hba::dsp::Lr4Allpass, 2> dryApR_{};
    PathFade dryFade_{};

    using SplitLine =
        detail::LinearSplitLine<law::kOttLowMaxHalf, law::kOttHighMaxHalf, law::ottSplitDelay(law::kMaxSplitRate)>;
    law::OttLowTaps lowTaps_{};
    law::OttHighTaps highWindow_{};
    law::OttHighTaps highTaps_{};
    // What Precision's splits are read through: the kernels now, and those before them while the two crossfade.
    struct Kernels {
        detail::RingKernel<law::kOttLowMaxHalf> low{};
        detail::RingKernel<law::kOttHighMaxHalf> high{};
    };
    static constexpr double kKernelSeconds = 0.008;
    std::array<Kernels, 2> kernels_{};
    std::size_t kernel_ = 0;
    hba::dsp::Ramp kernelFade_{1.0, 0.0, 1.0, 0};
    int kernelSteps_ = 384;
    bool kernelsPlayed_ = false;
    SplitLine splitL_{};
    SplitLine splitR_{};
    int lowHalf_ = 0;
    int highHalf_ = 0;

    std::array<double, 3> rmsCoef_{0.01, 0.01, 0.01};
    std::array<double, 3> attCoef_{0.01, 0.01, 0.01};
    std::array<double, 3> relCoef_{0.001, 0.001, 0.001};
    double staticSmoothCoef_ = 0.0025;

    std::array<double, 3> envSq_{};
    std::array<double, 3> bandDb_{-90.0, -90.0, -90.0};
    std::array<double, 3> dynGainDb_{0.0, 0.0, 0.0};
    std::array<double, 3> staticGainDb_{0.0, 0.0, 0.0};
    std::array<double, 3> gainDb_{0.0, 0.0, 0.0};
};

} // namespace cr
