// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor Master Spatial FX: 4-Voice Quadrature BBD Dimension Ensemble, Sync/Free Ping-Pong Echo,
// Diffused Modulated 8-Line Unitary Hadamard Dark Chamber, 2-Pole 120 Hz Sub Mono Lock, Stereo Width & Peak Limiter.
// Zero audio-thread allocations; FDN sleeps at 0% CPU when dry & quiet.
#pragma once

#include "vr/params.h"

#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace vr::dsp {

struct SpaceFx {
    static constexpr double kTwoPi = 2.0 * std::numbers::pi_v<double>;
    static constexpr int kFdnLines = 8;
    static constexpr int kDiffStages = 4; // 2 stereo input allpass diffusers (2 L + 2 R)
    static constexpr std::array<double, kFdnLines> kFdnMs{23.3, 29.7, 36.1, 43.9, 52.3, 61.7, 71.9, 83.1};
    // What the delay's and the chamber's saturators keep of a quiet sound, each time around.
    static constexpr double kDelayLoopGain = 0.95;
    static constexpr double kFdnLoopGain = 0.94;

    double fs = 48000.0;

    // 4-Voice Quadrature BBD Dimension Chorus (4096-sample stereo ring buffer: safe up to 192 kHz!)
    static constexpr int kChorusSize = 4096;
    static constexpr int kChorusMask = kChorusSize - 1;
    std::array<double, kChorusSize> chorusL{};
    std::array<double, kChorusSize> chorusR{};
    int chorusWrite = 0;
    double chorusPhaseA = 0.0;
    double chorusPhaseB = 0.0;
    double chorusLpL = 0.0;
    double chorusLpR = 0.0;
    double chorusHpL = 0.0;
    double chorusHpR = 0.0;

    // Stereo / Ping-Pong Delay (allocated once in prepare() for >= 4.1 s at any sample rate)
    std::vector<double> delayBufL;
    std::vector<double> delayBufR;
    int delayMask = 0;
    int delayWrite = 0;
    double delaySmoothedSamples = 12000.0;
    double delayDampL = 0.0;
    double delayDampR = 0.0;
    double delayHpL = 0.0;
    double delayHpR = 0.0;

    // 2-Stage Stereo Input Schroeder Allpass Diffusers (eliminates metallic comb flutter on sharp LPG transients)
    std::array<std::vector<double>, kDiffStages> diffBufs;
    std::array<int, kDiffStages> diffLen{211, 563, 241, 631};
    std::array<int, kDiffStages> diffPos{};

    // 8-Line Unitary Hadamard Modulated Dark Chamber FDN (allocated once in prepare())
    std::array<std::vector<double>, kFdnLines> fdnBufs;
    std::array<int, kFdnLines> fdnBufSize{};
    std::array<double, kFdnLines> fdnBaseDelay{};
    std::array<int, kFdnLines> fdnWrite{};
    std::array<double, kFdnLines> fdnLp{};
    std::array<double, kFdnLines> fdnHp{};
    double fdnEnergy = 0.0;
    double fdnEnergyG = 0.00014;
    double fdnModPhaseA = 0.0;
    double fdnModPhaseB = 0.0;

    // 2-pole Butterworth 120 Hz SVF HPF on Side channel for tight Sub Mono Lock
    double subIc1 = 0.0;
    double subIc2 = 0.0;
    bool prevSubMono = false;

    // Precomputed sample-rate filter coefficients
    double bbdLpG = 0.5;
    double bbdHpG = 0.015;
    double delaySmoothG = 0.0005;
    double delayLpG = 0.5;
    double delayHpG = 0.01;
    double fdnHpG = 0.012;
    double subSvfG = 0.01;
    double limAtkG = 0.05;
    double limRelG = 0.0003;
    double paramSmoothG = 0.005;

    // Smoothed mix & output gains (prevents chunk-rate zippering)
    double smChorusMix = 0.0;
    double smDelayMix = 0.0;
    double smSpaceMix = 0.0;
    double smOutGain = 1.0;
    bool smoothPrimed = false;

    // Protective smooth peak limiter state
    double limEnv = 1.0;
    float lastGrDb = 0.0f;

    void computeRateCoefs() noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);
        bbdLpG = 1.0 - std::exp(-kTwoPi * std::min(8200.0, safeFs * 0.42) / safeFs);
        bbdHpG = 1.0 - std::exp(-kTwoPi * 130.0 / safeFs);
        delaySmoothG = 1.0 - std::exp(-1.0 / (0.045 * safeFs));
        delayLpG = 1.0 - std::exp(-kTwoPi * std::min(5500.0, safeFs * 0.42) / safeFs);
        delayHpG = 1.0 - std::exp(-kTwoPi * 85.0 / safeFs);
        fdnHpG = 1.0 - std::exp(-kTwoPi * 95.0 / safeFs);
        subSvfG = std::tan(std::numbers::pi_v<double> * 120.0 / safeFs);
        limAtkG = 1.0 - std::exp(-1.0 / (0.0004 * safeFs));
        limRelG = 1.0 - std::exp(-1.0 / (0.065 * safeFs));
        paramSmoothG = 1.0 - std::exp(-1.0 / (0.008 * safeFs));
        fdnEnergyG = 1.0 - std::exp(-1.0 / (0.150 * safeFs));
    }

    void prepare(double sampleRate) {
        fs = std::max(sampleRate, 8000.0);
        computeRateCoefs();

        // The longest synced delay at the slowest tempo, and its smoothing.
        constexpr double kLongestDelay = std::ranges::max(kDelaySyncQuarters) * 60.0 / kMinBpm + 0.1;
        int dSize = 4096;
        const int need = static_cast<int>(std::ceil(fs * kLongestDelay)) + 64;
        while (dSize < need)
            dSize <<= 1;
        delayBufL.assign(static_cast<std::size_t>(dSize), 0.0);
        delayBufR.assign(static_cast<std::size_t>(dSize), 0.0);
        delayMask = dSize - 1;

        // Allocate 2-stage stereo Schroeder input diffusers.
        constexpr std::array<double, kDiffStages> kDiffMs{4.3, 11.7, 5.1, 13.1};
        for (int i = 0; i < kDiffStages; ++i) {
            const int len =
                std::max(16, static_cast<int>(std::lround(kDiffMs[static_cast<std::size_t>(i)] * 0.001 * fs)));
            diffLen[static_cast<std::size_t>(i)] = len;
            diffBufs[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(len), 0.0);
        }

        // Allocate 8-line unitary Hadamard modulated dark chamber FDN delay lines (with modulation headroom).
        const int modPad = std::max(16, static_cast<int>(std::ceil(0.0020 * fs)));
        for (int i = 0; i < kFdnLines; ++i) {
            const double baseSamp = std::max(32.0, kFdnMs[static_cast<std::size_t>(i)] * 0.001 * fs);
            const int sz = static_cast<int>(std::ceil(baseSamp)) + modPad + 8;
            fdnBaseDelay[static_cast<std::size_t>(i)] = baseSamp;
            fdnBufSize[static_cast<std::size_t>(i)] = sz;
            fdnBufs[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(sz), 0.0);
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        computeRateCoefs();
        for (int i = 0; i < kChorusSize; ++i) {
            chorusL[static_cast<std::size_t>(i)] = 0.0;
            chorusR[static_cast<std::size_t>(i)] = 0.0;
        }
        chorusWrite = 0;
        chorusPhaseA = 0.0;
        chorusPhaseB = 0.37;
        chorusLpL = 0.0;
        chorusLpR = 0.0;
        chorusHpL = 0.0;
        chorusHpR = 0.0;

        for (std::size_t i = 0; i < delayBufL.size(); ++i)
            delayBufL[i] = 0.0;
        for (std::size_t i = 0; i < delayBufR.size(); ++i)
            delayBufR[i] = 0.0;
        delayWrite = 0;
        delaySmoothedSamples = (delayMask > 32) ? std::min(fs * 0.35, static_cast<double>(delayMask - 16)) : 12000.0;
        delayDampL = 0.0;
        delayDampR = 0.0;
        delayHpL = 0.0;
        delayHpR = 0.0;

        for (int i = 0; i < kDiffStages; ++i) {
            auto& b = diffBufs[static_cast<std::size_t>(i)];
            for (std::size_t j = 0; j < b.size(); ++j)
                b[j] = 0.0;
            diffPos[static_cast<std::size_t>(i)] = 0;
        }

        for (int i = 0; i < kFdnLines; ++i) {
            auto& b = fdnBufs[static_cast<std::size_t>(i)];
            for (std::size_t j = 0; j < b.size(); ++j)
                b[j] = 0.0;
            fdnWrite[static_cast<std::size_t>(i)] = 0;
            fdnLp[static_cast<std::size_t>(i)] = 0.0;
            fdnHp[static_cast<std::size_t>(i)] = 0.0;
        }
        fdnEnergy = 0.0;
        fdnModPhaseA = 0.0;
        fdnModPhaseB = 0.25;
        subIc1 = 0.0;
        subIc2 = 0.0;
        prevSubMono = false;
        smoothPrimed = false;
        limEnv = 1.0;
        lastGrDb = 0.0f;
    }

    static inline double readLinearMask(const double* buf, int mask, int writePos,
                                        double delaySamples) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delaySamples, 1.0, static_cast<double>(mask - 2));
        const double rPos = static_cast<double>(writePos) - d;
        const int i0 = static_cast<int>(std::floor(rPos));
        const double frac = rPos - static_cast<double>(i0);
        const double y0 = buf[static_cast<std::size_t>(i0 & mask)];
        const double y1 = buf[static_cast<std::size_t>((i0 + 1) & mask)];
        return y0 + frac * (y1 - y0);
    }

    static inline double readLinearMod(const double* buf, int size, int writePos,
                                       double delaySamples) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delaySamples, 1.0, static_cast<double>(size - 2));
        double rPos = static_cast<double>(writePos) - d;
        while (rPos < 0.0)
            rPos += static_cast<double>(size);
        const int i0 = static_cast<int>(rPos) % size;
        const int i1 = (i0 + 1) % size;
        const double frac = rPos - std::floor(rPos);
        return buf[static_cast<std::size_t>(i0)] +
               frac * (buf[static_cast<std::size_t>(i1)] - buf[static_cast<std::size_t>(i0)]);
    }

    inline double tickDiffuser(int stage, double x) noexcept HBA_NONBLOCKING {
        const auto idx = static_cast<std::size_t>(stage);
        auto& b = diffBufs[idx];
        const int len = diffLen[idx];
        const int pos = diffPos[idx];
        const double delayed = b[static_cast<std::size_t>(pos)];
        constexpr double g = 0.55;
        const double v = x + g * delayed;
        b[static_cast<std::size_t>(pos)] = v;
        diffPos[idx] = (pos + 1) % len;
        return delayed - g * v;
    }

    struct ChunkCache {
        double targetChMix = 0.0;
        double targetDelayMix = 0.0;
        double targetSpaceMix = 0.0;
        double targetOutGain = 1.0;
        double delayFb = 0.0;
        double delayTargetSamples = 12000.0;
        bool pingPong = true;
        double spaceDec = 0.0;
        double spaceDampG = 0.2;
        double width = 1.0;
        bool subMono = true;
        bool limitOn = true;
        double ceilingLin = 0.944;
    };

    static double delaySeconds(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
        const int timeChoice = p.choice(ParamId::delayTime);
        if (timeChoice < 7)
            return kDelaySyncQuarters[static_cast<std::size_t>(timeChoice)] *
                   (60.0 / std::clamp(bpm, kMinBpm, kMaxBpm));
        return std::clamp(static_cast<double>(p[ParamId::delayFreeMs]), 20.0, 1200.0) * 0.001;
    }

    static double fdnFeedback(double decay) noexcept HBA_NONBLOCKING { return 0.30 + 0.64 * decay; }

    // How long the delay and the chamber hold a sound that stops, down to -60 dB.
    static double tailSeconds(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
        const auto passes = [](double loopGain) noexcept HBA_NONBLOCKING {
            return loopGain > 0.0 ? 1.0 + std::ceil(-3.0 / std::log10(loopGain)) : 1.0;
        };
        double seconds = 0.0;
        if (p[ParamId::delayMix] > 0.0f)
            seconds += delaySeconds(p, bpm) *
                       passes(kDelayLoopGain * std::clamp(static_cast<double>(p[ParamId::delayFb]), 0.0, 0.92));
        if (p[ParamId::spaceMix] > 0.0f) {
            const double decay = std::clamp(static_cast<double>(p[ParamId::spaceDecay]), 0.0, 0.95);
            seconds += kFdnMs.back() * 0.001 * passes(kFdnLoopGain * fdnFeedback(decay));
        }
        return seconds;
    }

    ChunkCache prepareChunk(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);
        ChunkCache c{};
        c.targetChMix = std::clamp(static_cast<double>(p[ParamId::chorusMix]), 0.0, 1.0);
        c.targetDelayMix = std::clamp(static_cast<double>(p[ParamId::delayMix]), 0.0, 1.0);
        c.targetSpaceMix = std::clamp(static_cast<double>(p[ParamId::spaceMix]), 0.0, 1.0);
        c.delayFb = std::clamp(static_cast<double>(p[ParamId::delayFb]), 0.0, 0.92);
        c.pingPong = p.on(ParamId::delayPingPong);
        c.spaceDec = std::clamp(static_cast<double>(p[ParamId::spaceDecay]), 0.0, 0.95);
        c.spaceDampG = 1.0 - std::exp(-kTwoPi * (1900.0 + 4600.0 * (1.0 - c.spaceDec * 0.55)) / safeFs);
        c.width = std::clamp(static_cast<double>(p[ParamId::stereoWidth]), 0.0, 2.0);
        c.subMono = p.on(ParamId::subMonoLock);
        c.limitOn = p.on(ParamId::limit);

        const double outDb = std::clamp(static_cast<double>(p[ParamId::outputGain]), -24.0, 12.0);
        c.targetOutGain = std::pow(10.0, outDb / 20.0);
        const double ceilDb = std::clamp(static_cast<double>(p[ParamId::ceiling]), -12.0, 0.0);
        c.ceilingLin = std::pow(10.0, ceilDb / 20.0);

        if (delayMask > 0) {
            c.delayTargetSamples = std::clamp(delaySeconds(p, bpm) * safeFs, 16.0, static_cast<double>(delayMask - 16));
        }

        if (!smoothPrimed) {
            smChorusMix = c.targetChMix;
            smDelayMix = c.targetDelayMix;
            smSpaceMix = c.targetSpaceMix;
            smOutGain = c.targetOutGain;
            limEnv = c.ceilingLin;
            smoothPrimed = true;
        }
        return c;
    }

    void processSample(double& l, double& r, const ChunkCache& c) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);

        smChorusMix += paramSmoothG * (c.targetChMix - smChorusMix);
        smDelayMix += paramSmoothG * (c.targetDelayMix - smDelayMix);
        smSpaceMix += paramSmoothG * (c.targetSpaceMix - smSpaceMix);
        smOutGain += paramSmoothG * (c.targetOutGain - smOutGain);

        // 1. 4-Voice Quadrature BBD Dimension Ensemble (130 Hz HPF on wet return keeps bass rock-solid!)
        chorusL[static_cast<std::size_t>(chorusWrite)] = l;
        chorusR[static_cast<std::size_t>(chorusWrite)] = r;
        if (smChorusMix > 1.0e-4) {
            chorusPhaseA += 0.48 / safeFs;
            if (chorusPhaseA >= 1.0)
                chorusPhaseA -= 1.0;
            chorusPhaseB += 0.81 / safeFs;
            if (chorusPhaseB >= 1.0)
                chorusPhaseB -= 1.0;
            const double sA = std::sin(kTwoPi * chorusPhaseA);
            const double cA = std::cos(kTwoPi * chorusPhaseA);
            const double sB = std::sin(kTwoPi * chorusPhaseB);
            const double cB = std::cos(kTwoPi * chorusPhaseB);

            const double tL1 =
                readLinearMask(chorusR.data(), kChorusMask, chorusWrite, (0.0062 + 0.0026 * sA) * safeFs);
            const double tL2 =
                readLinearMask(chorusL.data(), kChorusMask, chorusWrite, (0.0098 - 0.0022 * cB) * safeFs);
            const double tR1 =
                readLinearMask(chorusL.data(), kChorusMask, chorusWrite, (0.0068 + 0.0026 * cA) * safeFs);
            const double tR2 =
                readLinearMask(chorusR.data(), kChorusMask, chorusWrite, (0.0104 + 0.0022 * sB) * safeFs);

            const double rawWetL = 0.52 * (tL1 + tL2);
            const double rawWetR = 0.52 * (tR1 + tR2);
            chorusLpL += bbdLpG * (rawWetL - chorusLpL);
            chorusLpR += bbdLpG * (rawWetR - chorusLpR);
            chorusHpL += bbdHpG * (chorusLpL - chorusHpL);
            chorusHpR += bbdHpG * (chorusLpR - chorusHpR);
            const double wetL = chorusLpL - chorusHpL;
            const double wetR = chorusLpR - chorusHpR;

            l = l * (1.0 - 0.24 * smChorusMix) + wetL * (0.64 * smChorusMix);
            r = r * (1.0 - 0.24 * smChorusMix) + wetR * (0.64 * smChorusMix);
        }
        chorusWrite = (chorusWrite + 1) & kChorusMask;

        // 2. Sync / Free Ping-Pong Stereo Delay
        if (delayMask > 0 && !delayBufL.empty() && !delayBufR.empty()) {
            delaySmoothedSamples += delaySmoothG * (c.delayTargetSamples - delaySmoothedSamples);

            const double tapL = readLinearMask(delayBufL.data(), delayMask, delayWrite, delaySmoothedSamples);
            const double tapR =
                readLinearMask(delayBufR.data(), delayMask, delayWrite,
                               c.pingPong ? delaySmoothedSamples
                                          : std::min(delaySmoothedSamples * 1.018, static_cast<double>(delayMask - 8)));

            delayDampL += delayLpG * (tapL - delayDampL);
            delayDampR += delayLpG * (tapR - delayDampR);
            delayHpL += delayHpG * (delayDampL - delayHpL);
            delayHpR += delayHpG * (delayDampR - delayHpR);
            const double fbL = std::tanh((delayDampL - delayHpL) * kDelayLoopGain) * c.delayFb;
            const double fbR = std::tanh((delayDampR - delayHpR) * kDelayLoopGain) * c.delayFb;

            if (c.pingPong) {
                const double monoIn = 0.707 * (l + r);
                delayBufL[static_cast<std::size_t>(delayWrite)] = monoIn + fbR;
                delayBufR[static_cast<std::size_t>(delayWrite)] = fbL;
            } else {
                delayBufL[static_cast<std::size_t>(delayWrite)] = l + fbL;
                delayBufR[static_cast<std::size_t>(delayWrite)] = r + fbR;
            }
            delayWrite = (delayWrite + 1) & delayMask;

            if (smDelayMix > 1.0e-4) {
                l += tapL * smDelayMix * 0.78;
                r += tapR * smDelayMix * 0.78;
            }
        }

        // 3. Diffused Modulated 8-Line Unitary Hadamard Dark Chamber (sleeps at 0% CPU when dry & quiet)
        const bool fdnReady = !fdnBufs[0].empty() && !diffBufs[0].empty();
        if (fdnReady && (smSpaceMix > 1.0e-4 || fdnEnergy > 1.0e-8)) {
            fdnModPhaseA += 0.29 / safeFs;
            if (fdnModPhaseA >= 1.0)
                fdnModPhaseA -= 1.0;
            fdnModPhaseB += 0.41 / safeFs;
            if (fdnModPhaseB >= 1.0)
                fdnModPhaseB -= 1.0;
            const double modAmp = 0.00055 * safeFs;
            const double sA = std::sin(kTwoPi * fdnModPhaseA) * modAmp;
            const double cA = std::cos(kTwoPi * fdnModPhaseA) * modAmp;
            const double sB = std::sin(kTwoPi * fdnModPhaseB) * modAmp;
            const double cB = std::cos(kTwoPi * fdnModPhaseB) * modAmp;
            const std::array<double, kFdnLines> modOff{sA, cA, -sA, -cA, sB, cB, -sB, -cB};

            const double gFb = fdnFeedback(c.spaceDec);
            std::array<double, kFdnLines> rd{};
            double stepE = 0.0;
            for (int i = 0; i < kFdnLines; ++i) {
                const auto idx = static_cast<std::size_t>(i);
                const double raw =
                    readLinearMod(fdnBufs[idx].data(), fdnBufSize[idx], fdnWrite[idx], fdnBaseDelay[idx] + modOff[idx]);
                fdnLp[idx] += c.spaceDampG * (raw - fdnLp[idx]);
                fdnHp[idx] += fdnHpG * (fdnLp[idx] - fdnHp[idx]);
                rd[idx] = fdnLp[idx] - fdnHp[idx];
                stepE += std::abs(rd[idx]);
            }

            // Fast Sylvester-Hadamard H8 orthogonal transform (norm = 1/sqrt(8) = 0.35355339, strictly unitary!)
            const double a0 = rd[0] + rd[1], a1 = rd[0] - rd[1];
            const double a2 = rd[2] + rd[3], a3 = rd[2] - rd[3];
            const double a4 = rd[4] + rd[5], a5 = rd[4] - rd[5];
            const double a6 = rd[6] + rd[7], a7 = rd[6] - rd[7];

            const double b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
            const double b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;

            constexpr double kInvSqrt8 = 0.35355339059327376;
            const std::array<double, kFdnLines> h{
                (b0 + b4) * kInvSqrt8, (b1 + b5) * kInvSqrt8, (b2 + b6) * kInvSqrt8, (b3 + b7) * kInvSqrt8,
                (b0 - b4) * kInvSqrt8, (b1 - b5) * kInvSqrt8, (b2 - b6) * kInvSqrt8, (b3 - b7) * kInvSqrt8,
            };

            // 2-stage stereo input diffusion smears transient spikes into lush velvet reflections!
            const double send = (smSpaceMix > 1.0e-4) ? 0.38 : 0.0;
            const double dL = tickDiffuser(1, tickDiffuser(0, l * send));
            const double dR = tickDiffuser(3, tickDiffuser(2, r * send));
            stepE += std::abs(dL) + std::abs(dR);

            const std::array<double, kFdnLines> inj{dL,       dR,        -dL * 0.8, dR * 0.8,
                                                    dR * 0.7, -dL * 0.7, dL * 0.6,  -dR * 0.6};
            for (int i = 0; i < kFdnLines; ++i) {
                const auto idx = static_cast<std::size_t>(i);
                const double nxt = std::tanh((inj[idx] + gFb * h[idx]) * kFdnLoopGain);
                fdnBufs[idx][static_cast<std::size_t>(fdnWrite[idx])] = nxt;
                fdnWrite[idx] = (fdnWrite[idx] + 1) % fdnBufSize[idx];
            }
            fdnEnergy += fdnEnergyG * (stepE - fdnEnergy);

            if (smSpaceMix > 1.0e-4) {
                const double wetL = 0.36 * (rd[0] + rd[2] - rd[4] + rd[6]);
                const double wetR = 0.36 * (rd[1] - rd[3] + rd[5] + rd[7]);
                l = l * (1.0 - 0.25 * smSpaceMix) + wetL * smSpaceMix * 0.92;
                r = r * (1.0 - 0.25 * smSpaceMix) + wetR * smSpaceMix * 0.92;
            }
        }

        // 4. Stereo Width + 2-Pole Butterworth 120 Hz Sub Mono Lock on Side
        const double mid = 0.5 * (l + r);
        double side = 0.5 * (l - r) * c.width;
        if (c.subMono) {
            constexpr double kButter = 1.41421356237;
            const double g = subSvfG;
            const double a1 = 1.0 / (1.0 + g * (g + kButter));
            const double a2 = g * a1;
            const double a3 = g * a2;
            const double v3 = side - subIc2;
            const double v1 = a1 * subIc1 + a2 * v3;
            const double v2 = subIc2 + a2 * subIc1 + a3 * v3;
            subIc1 = 2.0 * v1 - subIc1;
            subIc2 = 2.0 * v2 - subIc2;
            side = side - kButter * v1 - v2; // 12 dB/oct Butterworth HPF on Side
        } else if (prevSubMono) {
            subIc1 = 0.0;
            subIc2 = 0.0;
        }
        prevSubMono = c.subMono;
        l = mid + side;
        r = mid - side;

        // 5. Smoothed Master Output Gain & Protective Ceiling Limiter
        l *= smOutGain;
        r *= smOutGain;

        if (c.limitOn) {
            const double peak = std::max(std::abs(l), std::abs(r));
            const double targetEnv = std::max(peak, c.ceilingLin);
            limEnv += ((targetEnv > limEnv) ? limAtkG : limRelG) * (targetEnv - limEnv);
            const double gr = (limEnv > c.ceilingLin) ? (c.ceilingLin / limEnv) : 1.0;
            l *= gr;
            r *= gr;
            const double clipGr = hba::dsp::softClipLinked(l, r, c.ceilingLin * 0.90, c.ceilingLin);
            const double totGr = std::clamp(gr * clipGr, 1.0e-4, 1.0);
            lastGrDb = static_cast<float>(20.0 * std::log10(totGr));
        } else {
            lastGrDb = 0.0f;
        }
    }
};

} // namespace vr::dsp
