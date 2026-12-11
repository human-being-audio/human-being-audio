// SPDX-License-Identifier: AGPL-3.0-or-later
// Halide output Space chain:
//   1. Three-phase (0 / 120 / 240 deg) Symphonic Stereo Ensemble Chorus
//   2. Six-stage stereo cascaded allpass Phaser
//   3. Eight-tap Hadamard Crystal Diffusion Stereo Echo
// All zero-allocation and [[clang::nonblocking]].
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace hl {

inline int nextPow2Clamped(int needed, int lo, int hi) noexcept {
    int p = lo;
    while (p < needed && p < hi)
        p <<= 1;
    return std::clamp(p, lo, hi);
}

struct SymphonicEnsemble {
    std::vector<float> bufL;
    std::vector<float> bufR;
    int bufSize = 0;
    int mask = 0;
    int writePos = 0;
    double lfoCos = 1.0;
    double lfoSin = 0.0;
    double lfoCosInc = 1.0;
    double lfoSinInc = 0.0;
    double lastRateHz = -1.0;
    double lastRateSr = -1.0;
    int renormCounter = 0;
    double dampL = 0.0;
    double dampR = 0.0;
    double dampAlpha = 0.288;
    double cachedSr = 48000.0;
    double lastMix = -1.0;
    double cachedDryG = 1.0;
    double cachedWetG = 0.0;

    void prepare(double sampleRate) {
        const double fs = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, 8000.0, 768000.0);
        cachedSr = fs;
        constexpr double kTwoPiD = 6.28318530717958647692;
        dampAlpha = std::exp(-kTwoPiD * 9500.0 / fs);
        const int need = static_cast<int>(std::ceil(fs * 0.030)) + 16;
        bufSize = nextPow2Clamped(need, 2048, 8192);
        mask = bufSize - 1;
        bufL.assign(static_cast<std::size_t>(bufSize), 0.0f);
        bufR.assign(static_cast<std::size_t>(bufSize), 0.0f);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        float* l = bufL.data();
        float* r = bufR.data();
        for (int i = 0; i < bufSize; ++i) {
            l[i] = 0.0f;
            r[i] = 0.0f;
        }
        writePos = 0;
        lfoCos = 1.0;
        lfoSin = 0.0;
        lastRateHz = -1.0;
        lastRateSr = -1.0;
        renormCounter = 0;
        dampL = 0.0;
        dampR = 0.0;
        lastMix = -1.0;
        cachedDryG = 1.0;
        cachedWetG = 0.0;
    }

    double readFrac(const std::vector<float>& buf, int wp, double delaySamples) const noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delaySamples, 2.0, static_cast<double>(bufSize - 4));
        const int di = static_cast<int>(std::floor(d));
        const double f = d - static_cast<double>(di);
        const int i0 = (wp - di) & mask;
        const int i1 = (wp - di - 1) & mask;
        return (1.0 - f) * static_cast<double>(buf[static_cast<std::size_t>(i0)]) +
               f * static_cast<double>(buf[static_cast<std::size_t>(i1)]);
    }

    void process(double sampleRate, double mix, double depth, double rateHz, double& ioL,
                 double& ioR) noexcept HBA_NONBLOCKING {
        if (bufSize < 64)
            return;
        bufL[static_cast<std::size_t>(writePos)] = static_cast<float>(ioL);
        bufR[static_cast<std::size_t>(writePos)] = static_cast<float>(ioR);

        constexpr double kTwoPiD = 6.28318530717958647692;
        const double fs = std::max(8000.0, sampleRate);
        const double rHz = std::clamp(rateHz, 0.05, 5.0);
        if (rHz != lastRateHz || fs != lastRateSr) {
            lastRateHz = rHz;
            lastRateSr = fs;
            const double w = kTwoPiD * rHz / fs;
            lfoCosInc = std::cos(w);
            lfoSinInc = std::sin(w);
        }
        const double nextCos = lfoCos * lfoCosInc - lfoSin * lfoSinInc;
        const double nextSin = lfoSin * lfoCosInc + lfoCos * lfoSinInc;
        lfoCos = nextCos;
        lfoSin = nextSin;
        if (++renormCounter >= 256) {
            renormCounter = 0;
            const double invR = 1.5 - 0.5 * (lfoCos * lfoCos + lfoSin * lfoSin);
            lfoCos *= invR;
            lfoSin *= invR;
        }

        if (mix <= 1.0e-5) {
            dampL = 0.0;
            dampR = 0.0;
            writePos = (writePos + 1) & mask;
            return;
        }

        // Three-phase 120-degree staggered taps derived algebraically from the unit phasor.
        constexpr double kSqrt3Over2 = 0.86602540378443864676;
        const double m0 = lfoSin;
        const double m1 = -0.5 * lfoSin + kSqrt3Over2 * lfoCos;
        const double m2 = -0.5 * lfoSin - kSqrt3Over2 * lfoCos;

        const double ms = fs * 0.001;
        const double swing = (0.8 + 4.4 * std::clamp(depth, 0.0, 1.0)) * ms;

        const double l0 = readFrac(bufL, writePos, 8.2 * ms + swing * m0);
        const double l1 = readFrac(bufR, writePos, 13.7 * ms + swing * m1);
        const double l2 = readFrac(bufL, writePos, 19.1 * ms + swing * m2);

        const double r0 = readFrac(bufR, writePos, 9.1 * ms - swing * m0);
        const double r1 = readFrac(bufL, writePos, 14.3 * ms - swing * m1);
        const double r2 = readFrac(bufR, writePos, 18.4 * ms - swing * m2);

        const double wetL = (0.42 * l0 + 0.34 * l1 + 0.34 * l2);
        const double wetR = (0.42 * r0 + 0.34 * r1 + 0.34 * r2);

        if (fs != cachedSr) {
            cachedSr = fs;
            dampAlpha = std::exp(-kTwoPiD * 9500.0 / fs);
        }
        dampL = (1.0 - dampAlpha) * wetL + dampAlpha * dampL;
        dampR = (1.0 - dampAlpha) * wetR + dampAlpha * dampR;

        const double m = std::clamp(mix, 0.0, 1.0);
        if (std::abs(m - lastMix) > 1.0e-4) {
            lastMix = m;
            cachedDryG = std::cos(0.5 * 3.14159265358979323846 * m * 0.72);
            cachedWetG = std::sin(0.5 * 3.14159265358979323846 * m);
        }
        ioL = ioL * cachedDryG + dampL * cachedWetG;
        ioR = ioR * cachedDryG + dampR * cachedWetG;

        writePos = (writePos + 1) & mask;
    }
};

struct StereoPhaser6 {
    static constexpr int kCtrlStride = 8;

    std::array<double, 6> stL{};
    std::array<double, 6> stR{};
    double fbL = 0.0;
    double fbR = 0.0;
    double lfoPhase = 0.0;
    double curAL = 0.85;
    double curAR = 0.85;
    double stepAL = 0.0;
    double stepAR = 0.0;
    int ctrlCountdown = 0;
    bool wasActive = false;

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : stL)
            x = 0.0;
        for (auto& x : stR)
            x = 0.0;
        fbL = 0.0;
        fbR = 0.0;
        lfoPhase = 0.0;
        curAL = 0.85;
        curAR = 0.85;
        stepAL = 0.0;
        stepAR = 0.0;
        ctrlCountdown = 0;
        wasActive = false;
    }

    static double run6(std::array<double, 6>& st, double a, double x) noexcept HBA_NONBLOCKING {
        double v = x;
        for (int i = 0; i < 6; ++i) {
            const double y = -a * v + st[static_cast<std::size_t>(i)];
            st[static_cast<std::size_t>(i)] = v + a * y;
            v = y;
        }
        return v;
    }

    void computeTargets(double fs, double phase, double& outAL, double& outAR) const noexcept HBA_NONBLOCKING {
        constexpr double kTwoPiD = 6.28318530717958647692;
        const double lfoL = 0.5 + 0.5 * std::sin(kTwoPiD * phase);
        const double lfoR = 0.5 + 0.5 * std::cos(kTwoPiD * phase);
        const double fL = 180.0 * std::exp2(4.6 * lfoL);
        const double fR = 180.0 * std::exp2(4.6 * lfoR);
        const double tL = std::tan(3.14159265358979323846 * std::min(fL, 0.42 * fs) / fs);
        const double tR = std::tan(3.14159265358979323846 * std::min(fR, 0.42 * fs) / fs);
        outAL = (1.0 - tL) / (1.0 + tL);
        outAR = (1.0 - tR) / (1.0 + tR);
    }

    void process(double sampleRate, double mix, double rateHz, double feedback, double& ioL,
                 double& ioR) noexcept HBA_NONBLOCKING {
        const double fs = std::max(8000.0, sampleRate);
        const double inc = std::clamp(rateHz, 0.02, 8.0) / fs;
        lfoPhase += inc;
        if (lfoPhase >= 1.0)
            lfoPhase -= 1.0;

        if (mix <= 1.0e-5) {
            if (wasActive) {
                for (auto& x : stL)
                    x = 0.0;
                for (auto& x : stR)
                    x = 0.0;
                fbL = 0.0;
                fbR = 0.0;
                ctrlCountdown = 0;
                wasActive = false;
            }
            return;
        }

        if (!wasActive) {
            wasActive = true;
            computeTargets(fs, lfoPhase, curAL, curAR);
            double nextAL = curAL, nextAR = curAR;
            double futurePhase = lfoPhase + inc * static_cast<double>(kCtrlStride);
            if (futurePhase >= 1.0)
                futurePhase -= 1.0;
            computeTargets(fs, futurePhase, nextAL, nextAR);
            stepAL = (nextAL - curAL) * (1.0 / static_cast<double>(kCtrlStride));
            stepAR = (nextAR - curAR) * (1.0 / static_cast<double>(kCtrlStride));
            ctrlCountdown = kCtrlStride;
        } else if (ctrlCountdown <= 0) {
            double nextAL = curAL, nextAR = curAR;
            double futurePhase = lfoPhase + inc * static_cast<double>(kCtrlStride);
            if (futurePhase >= 1.0)
                futurePhase -= 1.0;
            computeTargets(fs, futurePhase, nextAL, nextAR);
            stepAL = (nextAL - curAL) * (1.0 / static_cast<double>(kCtrlStride));
            stepAR = (nextAR - curAR) * (1.0 / static_cast<double>(kCtrlStride));
            ctrlCountdown = kCtrlStride;
        } else {
            curAL += stepAL;
            curAR += stepAR;
        }
        --ctrlCountdown;

        const double fb = std::clamp(feedback, -0.82, 0.82);
        const double wetL = run6(stL, curAL, ioL + fb * fbL);
        const double wetR = run6(stR, curAR, ioR + fb * fbR);
        fbL = std::tanh(wetL);
        fbR = std::tanh(wetR);

        const double m = std::clamp(mix, 0.0, 1.0);
        ioL = ioL * (1.0 - 0.5 * m) + wetL * (0.5 * m);
        ioR = ioR * (1.0 - 0.5 * m) + wetR * (0.5 * m);
    }
};

struct HadamardCrystalEcho {
    std::vector<float> mainL;
    std::vector<float> mainR;
    std::array<std::vector<float>, 8> diff;
    int mainSize = 0;
    int mainMask = 0;
    int diffSize = 0;
    int diffMask = 0;
    std::array<int, 8> diffWrite{};
    int mainWrite = 0;
    double dampL = 0.0;
    double dampR = 0.0;
    double smoothDelay = 0.0;
    bool delayInit = false;
    bool activeTail = false;
    int clearedSamples = 0;
    double cachedSr = 48000.0;
    double delayAlpha = 0.002;
    double lastDamp = -1.0;
    double lastDampSr = -1.0;
    double cachedDampPole = 0.4;

    static constexpr std::array<int, 8> kDiffLens{173, 281, 419, 577, 733, 941, 1187, 1451};

    void prepare(double sampleRate) {
        const double fs = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, 8000.0, 768000.0);
        cachedSr = fs;
        delayAlpha = 1.0 - std::exp(-1.0 / (0.0104 * fs));
        lastDamp = -1.0;
        lastDampSr = -1.0;
        // Up to 4.10 s so 1/1 synced delays stay unclamped down to ~59 BPM across 24..192 kHz.
        const int needMain = static_cast<int>(std::ceil(fs * 4.10)) + 16;
        mainSize = nextPow2Clamped(needMain, 65536, 524288);
        mainMask = mainSize - 1;
        mainL.assign(static_cast<std::size_t>(mainSize), 0.0f);
        mainR.assign(static_cast<std::size_t>(mainSize), 0.0f);

        const int needDiff = static_cast<int>(std::ceil(1500.0 * fs / 48000.0)) + 16;
        diffSize = nextPow2Clamped(needDiff, 2048, 8192);
        diffMask = diffSize - 1;
        for (auto& d : diff)
            d.assign(static_cast<std::size_t>(diffSize), 0.0f);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        float* ml = mainL.data();
        float* mr = mainR.data();
        for (int i = 0; i < mainSize; ++i) {
            ml[i] = 0.0f;
            mr[i] = 0.0f;
        }
        for (auto& d : diff) {
            float* dp = d.data();
            for (int i = 0; i < diffSize; ++i)
                dp[i] = 0.0f;
        }
        for (auto& x : diffWrite)
            x = 0;
        mainWrite = 0;
        dampL = 0.0;
        dampR = 0.0;
        smoothDelay = 0.0;
        delayInit = false;
        activeTail = false;
        clearedSamples = 0;
    }

    double readMain(const std::vector<float>& buf, int wp, double delay) const noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delay, 4.0, static_cast<double>(mainSize - 4));
        const int di = static_cast<int>(std::floor(d));
        const double f = d - static_cast<double>(di);
        const int i0 = (wp - di) & mainMask;
        const int i1 = (wp - di - 1) & mainMask;
        return (1.0 - f) * static_cast<double>(buf[static_cast<std::size_t>(i0)]) +
               f * static_cast<double>(buf[static_cast<std::size_t>(i1)]);
    }

    void process(double sampleRate, double mix, double delaySec, double feedback, double diffusion, double damp,
                 double& ioL, double& ioR) noexcept HBA_NONBLOCKING {
        if (mainSize < 64 || diffSize < 64)
            return;
        const double m = std::clamp(mix, 0.0, 1.0);
        if (m <= 1.0e-5) {
            if (!activeTail)
                return;
            // Bounded O(1)-per-sample backward scrub clears active delay tail first (~16 ms/s) and finishes the full
            // 262k-sample ring in ~85 ms @ 48 kHz without an audio-thread memset spike or stale re-enable bursts.
            constexpr int kScrubStride = 64;
            for (int k = 0; k < kScrubStride && clearedSamples < mainSize; ++k) {
                const int idx = (mainWrite - 1 - clearedSamples) & mainMask;
                mainL[static_cast<std::size_t>(idx)] = 0.0f;
                mainR[static_cast<std::size_t>(idx)] = 0.0f;
                if (clearedSamples < diffSize) {
                    for (int i = 0; i < 8; ++i) {
                        const int didx = (diffWrite[static_cast<std::size_t>(i)] - 1 - clearedSamples) & diffMask;
                        diff[static_cast<std::size_t>(i)][static_cast<std::size_t>(didx)] = 0.0f;
                    }
                }
                ++clearedSamples;
            }
            dampL = 0.0;
            dampR = 0.0;
            delayInit = false;
            if (clearedSamples >= mainSize) {
                activeTail = false;
                clearedSamples = 0;
            }
            return;
        }
        activeTail = true;
        clearedSamples = 0;

        const double fs = std::max(8000.0, sampleRate);
        if (fs != cachedSr) {
            cachedSr = fs;
            delayAlpha = 1.0 - std::exp(-1.0 / (0.0104 * fs));
        }
        const double targetDelay = std::clamp(delaySec * fs, 16.0, static_cast<double>(mainSize - 8));
        if (!delayInit) {
            smoothDelay = targetDelay;
            delayInit = true;
        } else {
            smoothDelay += delayAlpha * (targetDelay - smoothDelay);
        }

        // Read stereo ping-pong main delay taps (slight 1.00 : 0.75 stereo rhythm offset for wide space)
        const double tapL = readMain(mainL, mainWrite, smoothDelay);
        const double tapR = readMain(mainR, mainWrite, smoothDelay * 0.75);

        // 8-tap Hadamard orthogonal diffusion network
        std::array<double, 8> h{};
        const double srScale = fs / 48000.0;
        for (int i = 0; i < 8; ++i) {
            const int len =
                std::clamp(static_cast<int>(kDiffLens[static_cast<std::size_t>(i)] * srScale), 8, diffSize - 4);
            const int wp = diffWrite[static_cast<std::size_t>(i)];
            const int rp = (wp - len) & diffMask;
            h[static_cast<std::size_t>(i)] =
                static_cast<double>(diff[static_cast<std::size_t>(i)][static_cast<std::size_t>(rp)]);
        }

        // Fast Sylvester H8 butterfly (orthogonal, gain = 1/sqrt(8) = 0.35355339)
        auto step = [](double& a, double& b) noexcept {
            const double sum = a + b;
            const double dif = a - b;
            a = sum;
            b = dif;
        };
        for (int i = 0; i < 8; i += 2)
            step(h[static_cast<std::size_t>(i)], h[static_cast<std::size_t>(i + 1)]);
        for (int i = 0; i < 8; i += 4) {
            step(h[static_cast<std::size_t>(i)], h[static_cast<std::size_t>(i + 2)]);
            step(h[static_cast<std::size_t>(i + 1)], h[static_cast<std::size_t>(i + 3)]);
        }
        for (int i = 0; i < 4; ++i)
            step(h[static_cast<std::size_t>(i)], h[static_cast<std::size_t>(i + 4)]);

        constexpr double kInvSqrt8 = 0.35355339059327376220;
        const double diffAmt = std::clamp(diffusion, 0.0, 1.0);
        const double diffFb = 0.62 * diffAmt;
        for (int i = 0; i < 8; ++i) {
            const double src = (i & 1) ? tapR : tapL;
            const double inVal = 0.35 * src + diffFb * (h[static_cast<std::size_t>(i)] * kInvSqrt8);
            const int wp = diffWrite[static_cast<std::size_t>(i)];
            diff[static_cast<std::size_t>(i)][static_cast<std::size_t>(wp)] = static_cast<float>(std::tanh(inVal));
            diffWrite[static_cast<std::size_t>(i)] = (wp + 1) & diffMask;
        }

        const double cloudL = 0.5 * (h[0] + h[2] - h[4] + h[6]) * kInvSqrt8;
        const double cloudR = 0.5 * (h[1] - h[3] + h[5] + h[7]) * kInvSqrt8;
        const double wetL = tapL * (1.0 - 0.65 * diffAmt) + cloudL * (0.85 * diffAmt);
        const double wetR = tapR * (1.0 - 0.65 * diffAmt) + cloudR * (0.85 * diffAmt);

        // Sample-rate-invariant warm 1-pole damping in feedback path (cached per damp/sample-rate)
        const double clampedDamp = std::clamp(damp, 0.0, 1.0);
        if (clampedDamp != lastDamp || fs != lastDampSr) {
            lastDamp = clampedDamp;
            lastDampSr = fs;
            const double dampPole48 = 0.12 + 0.78 * clampedDamp;
            cachedDampPole = std::pow(dampPole48, 48000.0 / fs);
        }
        dampL = (1.0 - cachedDampPole) * wetL + cachedDampPole * dampL;
        dampR = (1.0 - cachedDampPole) * wetR + cachedDampPole * dampR;

        const double fb = std::clamp(feedback, 0.0, 0.90);
        // Cross-fed ping-pong write
        mainL[static_cast<std::size_t>(mainWrite)] = static_cast<float>(std::tanh(ioL + fb * dampR));
        mainR[static_cast<std::size_t>(mainWrite)] = static_cast<float>(std::tanh(ioR + fb * dampL));
        mainWrite = (mainWrite + 1) & mainMask;

        ioL += wetL * m * 0.68;
        ioR += wetR * m * 0.68;
    }
};

} // namespace hl
