// SPDX-License-Identifier: AGPL-3.0-or-later
// Varactor Master Spatial FX: BBD Dimension Chorus, Sync/Free Ping-Pong Echo, Dark Hadamard FDN Chamber,
// 2-Pole 120 Hz Sub Mono Lock, Stereo Width & Protective Peak Limiter. Zero audio-thread allocations.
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
    static constexpr int kFdnLines = 4;

    double fs = 48000.0;

    // Dimension BBD Chorus (4096-sample stereo ring buffer: safe up to 192 kHz!)
    static constexpr int kChorusSize = 4096;
    static constexpr int kChorusMask = kChorusSize - 1;
    std::array<double, kChorusSize> chorusL{};
    std::array<double, kChorusSize> chorusR{};
    int chorusWrite = 0;
    double chorusPhase = 0.0;
    double chorusLpL = 0.0;
    double chorusLpR = 0.0;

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

    // 4-Line Hadamard Dark Diffused Chamber (allocated once in prepare())
    std::array<std::vector<double>, kFdnLines> fdnBufs;
    std::array<int, kFdnLines> fdnLen{1487, 1933, 2503, 3191};
    std::array<int, kFdnLines> fdnPos{};
    std::array<double, kFdnLines> fdnLp{};
    double fdnEnergy = 0.0;
    double fdnEnergyG = 0.00014;
    double fdnModPhase = 0.0;

    // 2-pole Butterworth 120 Hz SVF HPF on Side channel for tight Sub Mono Lock
    double subIc1 = 0.0;
    double subIc2 = 0.0;
    bool prevSubMono = false;

    // Precomputed sample-rate filter coefficients
    double bbdG = 0.5;
    double delaySmoothG = 0.0005;
    double delayLpG = 0.5;
    double delayHpG = 0.01;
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
        bbdG = 1.0 - std::exp(-kTwoPi * std::min(8500.0, safeFs * 0.42) / safeFs);
        delaySmoothG = 1.0 - std::exp(-1.0 / (0.045 * safeFs));
        delayLpG = 1.0 - std::exp(-kTwoPi * std::min(5500.0, safeFs * 0.42) / safeFs);
        delayHpG = 1.0 - std::exp(-kTwoPi * 85.0 / safeFs);
        subSvfG = std::tan(std::numbers::pi_v<double> * 120.0 / safeFs);
        limAtkG = 1.0 - std::exp(-1.0 / (0.0004 * safeFs));
        limRelG = 1.0 - std::exp(-1.0 / (0.065 * safeFs));
        paramSmoothG = 1.0 - std::exp(-1.0 / (0.008 * safeFs));
        fdnEnergyG = 1.0 - std::exp(-1.0 / (0.150 * safeFs));
    }

    void prepare(double sampleRate) {
        fs = std::max(sampleRate, 8000.0);
        computeRateCoefs();

        // Allocate delay buffer for up to 4.1 s (supports 1/2 note at 30 BPM = 4.0 s).
        int dSize = 4096;
        const int need = static_cast<int>(std::ceil(fs * 4.1)) + 64;
        while (dSize < need)
            dSize <<= 1;
        delayBufL.assign(static_cast<std::size_t>(dSize), 0.0);
        delayBufR.assign(static_cast<std::size_t>(dSize), 0.0);
        delayMask = dSize - 1;

        // Allocate dark chamber FDN delay lines scaled to sample rate.
        constexpr std::array<double, kFdnLines> kBaseMs{31.1, 41.7, 53.3, 67.9};
        for (int i = 0; i < kFdnLines; ++i) {
            const int len = std::max(64, static_cast<int>(std::lround(kBaseMs[static_cast<std::size_t>(i)] * 0.001 * fs)));
            fdnLen[static_cast<std::size_t>(i)] = len;
            fdnBufs[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(len), 0.0);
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
        chorusPhase = 0.0;
        chorusLpL = 0.0;
        chorusLpR = 0.0;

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

        for (int i = 0; i < kFdnLines; ++i) {
            auto& b = fdnBufs[static_cast<std::size_t>(i)];
            for (std::size_t j = 0; j < b.size(); ++j)
                b[j] = 0.0;
            fdnPos[static_cast<std::size_t>(i)] = 0;
            fdnLp[static_cast<std::size_t>(i)] = 0.0;
        }
        fdnEnergy = 0.0;
        fdnModPhase = 0.0;
        subIc1 = 0.0;
        subIc2 = 0.0;
        prevSubMono = false;
        smoothPrimed = false;
        limEnv = 1.0;
        lastGrDb = 0.0f;
    }

    static inline double readLinear(const double* buf, int mask, int writePos, double delaySamples) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delaySamples, 1.0, static_cast<double>(mask - 2));
        const double rPos = static_cast<double>(writePos) - d;
        const int i0 = static_cast<int>(std::floor(rPos));
        const double frac = rPos - static_cast<double>(i0);
        const double y0 = buf[static_cast<std::size_t>(i0 & mask)];
        const double y1 = buf[static_cast<std::size_t>((i0 + 1) & mask)];
        return y0 + frac * (y1 - y0);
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

    ChunkCache prepareChunk(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);
        ChunkCache c{};
        c.targetChMix = std::clamp(static_cast<double>(p[ParamId::chorusMix]), 0.0, 1.0);
        c.targetDelayMix = std::clamp(static_cast<double>(p[ParamId::delayMix]), 0.0, 1.0);
        c.targetSpaceMix = std::clamp(static_cast<double>(p[ParamId::spaceMix]), 0.0, 1.0);
        c.delayFb = std::clamp(static_cast<double>(p[ParamId::delayFb]), 0.0, 0.92);
        c.pingPong = p.on(ParamId::delayPingPong);
        c.spaceDec = std::clamp(static_cast<double>(p[ParamId::spaceDecay]), 0.0, 0.95);
        c.spaceDampG = 1.0 - std::exp(-kTwoPi * (1600.0 + 4800.0 * (1.0 - c.spaceDec * 0.5)) / safeFs);
        c.width = std::clamp(static_cast<double>(p[ParamId::stereoWidth]), 0.0, 2.0);
        c.subMono = p.on(ParamId::subMonoLock);
        c.limitOn = p.on(ParamId::limit);

        const double outDb = std::clamp(static_cast<double>(p[ParamId::outputGain]), -24.0, 12.0);
        c.targetOutGain = std::pow(10.0, outDb / 20.0);
        const double ceilDb = std::clamp(static_cast<double>(p[ParamId::ceiling]), -12.0, 0.0);
        c.ceilingLin = std::pow(10.0, ceilDb / 20.0);

        if (delayMask > 0) {
            const int timeChoice = p.choice(ParamId::delayTime);
            double targetSec = 0.28;
            if (timeChoice < 7) {
                const double safeBpm = std::clamp(bpm, 30.0, 300.0);
                targetSec = kDelaySyncQuarters[static_cast<std::size_t>(timeChoice)] * (60.0 / safeBpm);
            } else {
                targetSec = std::clamp(static_cast<double>(p[ParamId::delayFreeMs]), 20.0, 1200.0) * 0.001;
            }
            c.delayTargetSamples = std::clamp(targetSec * safeFs, 16.0, static_cast<double>(delayMask - 16));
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

        // 1. Dimension BBD Chorus (quadrature modulated dual taps)
        chorusL[static_cast<std::size_t>(chorusWrite)] = l;
        chorusR[static_cast<std::size_t>(chorusWrite)] = r;
        if (smChorusMix > 1.0e-4) {
            chorusPhase += 0.55 / safeFs;
            if (chorusPhase >= 1.0)
                chorusPhase -= 1.0;
            const double lfoL = std::sin(kTwoPi * chorusPhase);
            const double lfoR = std::cos(kTwoPi * chorusPhase);
            const double dL = (0.0068 + 0.0034 * lfoL) * safeFs;
            const double dR = (0.0074 + 0.0034 * lfoR) * safeFs;
            const double tapL = readLinear(chorusL.data(), kChorusMask, chorusWrite, dL);
            const double tapR = readLinear(chorusR.data(), kChorusMask, chorusWrite, dR);
            chorusLpL += bbdG * (tapL - chorusLpL);
            chorusLpR += bbdG * (tapR - chorusLpR);
            l = l * (1.0 - 0.35 * smChorusMix) + chorusLpR * (0.65 * smChorusMix);
            r = r * (1.0 - 0.35 * smChorusMix) + chorusLpL * (0.65 * smChorusMix);
        }
        chorusWrite = (chorusWrite + 1) & kChorusMask;

        // 2. Sync / Free Ping-Pong Stereo Delay
        if (delayMask > 0 && !delayBufL.empty() && !delayBufR.empty()) {
            delaySmoothedSamples += delaySmoothG * (c.delayTargetSamples - delaySmoothedSamples);

            const double tapL = readLinear(delayBufL.data(), delayMask, delayWrite, delaySmoothedSamples);
            const double tapR = readLinear(
                delayBufR.data(), delayMask, delayWrite,
                c.pingPong ? delaySmoothedSamples
                           : std::min(delaySmoothedSamples * 1.018, static_cast<double>(delayMask - 8)));

            delayDampL += delayLpG * (tapL - delayDampL);
            delayDampR += delayLpG * (tapR - delayDampR);
            delayHpL += delayHpG * (delayDampL - delayHpL);
            delayHpR += delayHpG * (delayDampR - delayHpR);
            const double fbL = std::tanh((delayDampL - delayHpL) * 0.95) * c.delayFb;
            const double fbR = std::tanh((delayDampR - delayHpR) * 0.95) * c.delayFb;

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

        // 3. Dark Diffused Stereo Space (4-line unitary Hadamard FDN; sleeps at 0% CPU when dry & quiet)
        const bool fdnReady = !fdnBufs[0].empty();
        if (fdnReady && (smSpaceMix > 1.0e-4 || fdnEnergy > 1.0e-8)) {
            const double gFb = 0.25 + 0.67 * c.spaceDec;

            std::array<double, kFdnLines> rd{};
            double stepE = 0.0;
            for (int i = 0; i < kFdnLines; ++i) {
                const auto idx = static_cast<std::size_t>(i);
                const auto& b = fdnBufs[idx];
                const int pos = fdnPos[idx];
                const double raw = b[static_cast<std::size_t>(pos)];
                fdnLp[idx] += c.spaceDampG * (raw - fdnLp[idx]);
                rd[idx] = fdnLp[idx];
                stepE += std::abs(rd[idx]);
            }

            const double h0 = 0.5 * (rd[0] + rd[1] + rd[2] + rd[3]);
            const double h1 = 0.5 * (rd[0] - rd[1] + rd[2] - rd[3]);
            const double h2 = 0.5 * (rd[0] + rd[1] - rd[2] - rd[3]);
            const double h3 = 0.5 * (rd[0] - rd[1] - rd[2] + rd[3]);

            const double send = (smSpaceMix > 1.0e-4) ? 0.50 : 0.0;
            const double in0 = l * send;
            const double in1 = r * send;
            stepE += std::abs(in0) + std::abs(in1);
            const std::array<double, kFdnLines> nextVal{
                std::tanh((in0 + gFb * h0) * 0.95),
                std::tanh((in1 + gFb * h1) * 0.95),
                std::tanh((-in0 * 0.7 + gFb * h2) * 0.95),
                std::tanh((in1 * 0.7 + gFb * h3) * 0.95),
            };
            for (int i = 0; i < kFdnLines; ++i) {
                const auto idx = static_cast<std::size_t>(i);
                fdnBufs[idx][static_cast<std::size_t>(fdnPos[idx])] = nextVal[idx];
                fdnPos[idx] = (fdnPos[idx] + 1) % fdnLen[idx];
            }
            fdnEnergy += fdnEnergyG * (stepE - fdnEnergy);

            if (smSpaceMix > 1.0e-4) {
                const double wetL = 0.55 * (rd[0] + rd[2]);
                const double wetR = 0.55 * (rd[1] + rd[3]);
                l = l * (1.0 - 0.30 * smSpaceMix) + wetL * smSpaceMix * 0.85;
                r = r * (1.0 - 0.30 * smSpaceMix) + wetR * smSpaceMix * 0.85;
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
