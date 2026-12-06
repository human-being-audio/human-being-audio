// SPDX-License-Identifier: AGPL-3.0-or-later
// Stage 2: Phase-Coherent 3-Band Upward-Downward OTT.
//   - Direct mode (0 samples): LR4 phase-matched unity-sum crossover (ThreeBandSplit) with clean
//     bypass when Depth == 0 and static band gains == 0 dB so 0% Depth nulls to < -140 dB.
//   - Precision mode (128 samples): 257-tap Blackman-Harris symmetric FIR 3-band split whose bands
//     sum algebraically to x[n - 128] (< -140 dB unity null at 0% Depth at every crossover).
#pragma once

#include "cr/crest.h"
#include "cr/nonblocking.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/gain.h>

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
    static constexpr int kPrecisionDelay = law::kFirOttHalf; // 128 samples

    void prepare(double sampleRate) noexcept CR_NONBLOCKING {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        lastLoHz_ = -1.0;
        lastHiHz_ = -1.0;
        updateFilters(160.0, 2600.0);
        reset();
    }

    void reset() noexcept CR_NONBLOCKING {
        lr4L_.reset();
        lr4R_.reset();
        ringL_.fill(0.0);
        ringR_.fill(0.0);
        ringPos_ = 0;
        envSq_.fill(0.0);
        gainDb_.fill(0.0);
        bandDb_.fill(-90.0);
        gainSmooth_.fill(1.0);
    }

    void updateConfig(const OttConfig& cfg) noexcept CR_NONBLOCKING {
        cfg_ = cfg;
        const auto [lo, hi] = law::clampCrossovers(cfg.lowXoverHz, cfg.highXoverHz, sampleRate_);
        updateFilters(lo, hi);

        const double dt = 1.0 / sampleRate_;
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

    void process(double& left, double& right) noexcept CR_NONBLOCKING {
        const bool isUnity = cfg_.depth <= 1.0e-6 && std::abs(cfg_.tiltDb) <= 1.0e-6 &&
                             std::abs(cfg_.bandGainDb[0]) <= 1.0e-6 && std::abs(cfg_.bandGainDb[1]) <= 1.0e-6 &&
                             std::abs(cfg_.bandGainDb[2]) <= 1.0e-6;

        std::array<double, 3> bandL{};
        std::array<double, 3> bandR{};

        if (cfg_.linearPhase) {
            // Write current stereo sample into 257-tap circular ring.
            ringL_[static_cast<std::size_t>(ringPos_)] = left;
            ringR_[static_cast<std::size_t>(ringPos_)] = right;

            const int centerIdx = (ringPos_ - kPrecisionDelay + law::kFirOttTaps) % law::kFirOttTaps;
            const double centerL = ringL_[static_cast<std::size_t>(centerIdx)];
            const double centerR = ringR_[static_cast<std::size_t>(centerIdx)];

            if (isUnity) {
                ringPos_ = (ringPos_ + 1) % law::kFirOttTaps;
                // Keep band telemetry quiet/clean at unity bypass without altering sample values.
                const double lvl = 0.5 * (centerL * centerL + centerR * centerR);
                const double db = lvl > 1.0e-12 ? 10.0 * std::log10(lvl) : -90.0;
                for (std::size_t b = 0; b < 3; ++b) {
                    envSq_[b] += relCoef_[b] * (lvl * 0.333 - envSq_[b]);
                    bandDb_[b] = db;
                    gainDb_[b] = 0.0;
                    gainSmooth_[b] = 1.0;
                }
                left = centerL;
                right = centerR;
                return;
            }

            // Exploit even symmetry of the 257-tap linear-phase kernels (128 symmetric pairs + center tap).
            const double cLo = firLo_[static_cast<std::size_t>(kPrecisionDelay)];
            const double cHi = firHi_[static_cast<std::size_t>(kPrecisionDelay)];
            double loL = cLo * centerL;
            double loR = cLo * centerR;
            double loMidL = cHi * centerL;
            double loMidR = cHi * centerR;

            for (int m = 1; m <= kPrecisionDelay; ++m) {
                int iA = centerIdx - m;
                if (iA < 0)
                    iA += law::kFirOttTaps;
                int iB = centerIdx + m;
                if (iB >= law::kFirOttTaps)
                    iB -= law::kFirOttTaps;
                const double sumL = ringL_[static_cast<std::size_t>(iA)] + ringL_[static_cast<std::size_t>(iB)];
                const double sumR = ringR_[static_cast<std::size_t>(iA)] + ringR_[static_cast<std::size_t>(iB)];
                const double wLo = firLo_[static_cast<std::size_t>(kPrecisionDelay + m)];
                const double wHi = firHi_[static_cast<std::size_t>(kPrecisionDelay + m)];
                loL += wLo * sumL;
                loR += wLo * sumR;
                loMidL += wHi * sumL;
                loMidR += wHi * sumR;
            }

            ringPos_ = (ringPos_ + 1) % law::kFirOttTaps;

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

            if (isUnity) {
                for (std::size_t b = 0; b < 3; ++b) {
                    const double p = 0.5 * (bandL[b] * bandL[b] + bandR[b] * bandR[b]);
                    const double coef = p > envSq_[b] ? attCoef_[b] : relCoef_[b];
                    envSq_[b] += coef * (p - envSq_[b]);
                    bandDb_[b] = envSq_[b] > 1.0e-12 ? 10.0 * std::log10(envSq_[b]) : -90.0;
                    gainDb_[b] = 0.0;
                    gainSmooth_[b] = 1.0;
                }
                // Exact dry bypass at 0% Depth & 0 dB gains so Direct mode also nulls to < -140 dB.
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

            const double targetDb = law::ottBandGainDb(levelDb, cfg_.downThreshDb[ub], cfg_.downRatio, cfg_.upThreshDb[ub],
                                                       cfg_.upRatio, cfg_.depth, cfg_.bandGainDb[ub], cfg_.tiltDb, b);
            // Smooth gain in dB: fast attack when moving further into compression/expansion, release otherwise.
            const double gCoef = std::abs(targetDb) > std::abs(gainDb_[ub]) ? attCoef_[ub] : relCoef_[ub];
            gainDb_[ub] += gCoef * (targetDb - gainDb_[ub]);
            const double gLin = hba::dsp::dbToGain(gainDb_[ub]);
            gainSmooth_[ub] = gLin;

            outL += bandL[ub] * gLin;
            outR += bandR[ub] * gLin;
        }

        left = outL;
        right = outR;
    }

    const std::array<double, 3>& bandDb() const noexcept CR_NONBLOCKING { return bandDb_; }
    const std::array<double, 3>& gainDb() const noexcept CR_NONBLOCKING { return gainDb_; }
    const std::array<double, law::kFirOttTaps>& firLoKernel() const noexcept CR_NONBLOCKING { return firLo_; }
    const std::array<double, law::kFirOttTaps>& firHiKernel() const noexcept CR_NONBLOCKING { return firHi_; }

  private:
    void updateFilters(double loHz, double hiHz) noexcept CR_NONBLOCKING {
        if (std::abs(loHz - lastLoHz_) < 0.05 && std::abs(hiHz - lastHiHz_) < 0.05)
            return;
        lastLoHz_ = loHz;
        lastHiHz_ = hiHz;
        cLo_ = hba::dsp::butterworth(loHz, sampleRate_);
        cHi_ = hba::dsp::butterworth(hiHz, sampleRate_);
        law::designBlackmanHarrisLowpass<law::kFirOttHalf>(firLo_, loHz, sampleRate_);
        law::designBlackmanHarrisLowpass<law::kFirOttHalf>(firHi_, hiHz, sampleRate_);
    }

    double sampleRate_ = 48000.0;
    double lastLoHz_ = -1.0;
    double lastHiHz_ = -1.0;
    OttConfig cfg_{};

    hba::dsp::SvfCoefs cLo_{};
    hba::dsp::SvfCoefs cHi_{};
    hba::dsp::ThreeBandSplit lr4L_{};
    hba::dsp::ThreeBandSplit lr4R_{};

    std::array<double, law::kFirOttTaps> firLo_{};
    std::array<double, law::kFirOttTaps> firHi_{};
    std::array<double, law::kFirOttTaps> ringL_{};
    std::array<double, law::kFirOttTaps> ringR_{};
    int ringPos_ = 0;

    std::array<double, 3> rmsCoef_{0.01, 0.01, 0.01};
    std::array<double, 3> attCoef_{0.01, 0.01, 0.01};
    std::array<double, 3> relCoef_{0.001, 0.001, 0.001};

    std::array<double, 3> envSq_{};
    std::array<double, 3> bandDb_{-90.0, -90.0, -90.0};
    std::array<double, 3> gainDb_{0.0, 0.0, 0.0};
    std::array<double, 3> gainSmooth_{1.0, 1.0, 1.0};
};

} // namespace cr
