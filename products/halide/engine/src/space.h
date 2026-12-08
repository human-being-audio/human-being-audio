// SPDX-License-Identifier: AGPL-3.0-or-later
// Halide output Space chain:
//   1. Three-phase (0 / 120 / 240 deg) Symphonic Stereo Ensemble Chorus
//   2. Six-stage stereo cascaded allpass Phaser
//   3. Eight-tap Hadamard Crystal Diffusion Stereo Echo
// All zero-allocation and [[clang::nonblocking]].
#pragma once

#include "hl/nonblocking.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hl {

struct SymphonicEnsemble {
    static constexpr int kBufSize = 8192; // > 42 ms @ 192 kHz so all three staggered taps stay unclamped
    static constexpr int kMask = kBufSize - 1;

    std::array<float, kBufSize> bufL{};
    std::array<float, kBufSize> bufR{};
    int writePos = 0;
    double lfoPhase = 0.0;
    double dampL = 0.0;
    double dampR = 0.0;

    void reset() noexcept HL_NONBLOCKING {
        bufL.fill(0.0f);
        bufR.fill(0.0f);
        writePos = 0;
        lfoPhase = 0.0;
        dampL = 0.0;
        dampR = 0.0;
    }

    static double readFrac(const std::array<float, kBufSize>& buf, int wp, double delaySamples) noexcept
        HL_NONBLOCKING {
        const double d = std::clamp(delaySamples, 2.0, static_cast<double>(kBufSize - 4));
        const int di = static_cast<int>(std::floor(d));
        const double f = d - static_cast<double>(di);
        const int i0 = (wp - di) & kMask;
        const int i1 = (wp - di - 1) & kMask;
        return (1.0 - f) * static_cast<double>(buf[static_cast<std::size_t>(i0)])
               + f * static_cast<double>(buf[static_cast<std::size_t>(i1)]);
    }

    void process(double sampleRate, double mix, double depth, double rateHz, double& ioL,
                 double& ioR) noexcept HL_NONBLOCKING {
        bufL[static_cast<std::size_t>(writePos)] = static_cast<float>(ioL);
        bufR[static_cast<std::size_t>(writePos)] = static_cast<float>(ioR);

        const double inc = std::clamp(rateHz, 0.05, 5.0) / std::max(8000.0, sampleRate);
        lfoPhase += inc;
        if (lfoPhase >= 1.0)
            lfoPhase -= 1.0;

        if (mix <= 1.0e-5) {
            writePos = (writePos + 1) & kMask;
            return;
        }

        // Three-phase 120-degree staggered taps: lush wide shimmer without cyclical pitch wobble.
        constexpr double kTwoPiD = 6.28318530717958647692;
        constexpr double kShift120 = 2.09439510239319549231;
        const double th = kTwoPiD * lfoPhase;
        const double m0 = std::sin(th);
        const double m1 = std::sin(th + kShift120);
        const double m2 = std::sin(th + 2.0 * kShift120);

        const double ms = sampleRate * 0.001;
        const double swing = (0.8 + 4.4 * std::clamp(depth, 0.0, 1.0)) * ms;

        const double l0 = readFrac(bufL, writePos, 8.2 * ms + swing * m0);
        const double l1 = readFrac(bufR, writePos, 13.7 * ms + swing * m1);
        const double l2 = readFrac(bufL, writePos, 19.1 * ms + swing * m2);

        const double r0 = readFrac(bufR, writePos, 9.1 * ms - swing * m0);
        const double r1 = readFrac(bufL, writePos, 14.3 * ms - swing * m1);
        const double r2 = readFrac(bufR, writePos, 18.4 * ms - swing * m2);

        double wetL = (0.42 * l0 + 0.34 * l1 + 0.34 * l2);
        double wetR = (0.42 * r0 + 0.34 * r1 + 0.34 * r2);

        // Gentle analog warmth lowpass on chorus wet taps (~9 kHz at 48k).
        const double a = std::exp(-kTwoPiD * 9500.0 / std::max(8000.0, sampleRate));
        dampL = (1.0 - a) * wetL + a * dampL;
        dampR = (1.0 - a) * wetR + a * dampR;

        const double m = std::clamp(mix, 0.0, 1.0);
        const double dryG = std::cos(0.5 * 3.14159265358979323846 * m * 0.72);
        const double wetG = std::sin(0.5 * 3.14159265358979323846 * m);
        ioL = ioL * dryG + dampL * wetG;
        ioR = ioR * dryG + dampR * wetG;

        writePos = (writePos + 1) & kMask;
    }
};

struct StereoPhaser6 {
    std::array<double, 6> stL{};
    std::array<double, 6> stR{};
    double fbL = 0.0;
    double fbR = 0.0;
    double lfoPhase = 0.0;

    void reset() noexcept HL_NONBLOCKING {
        stL.fill(0.0);
        stR.fill(0.0);
        fbL = 0.0;
        fbR = 0.0;
        lfoPhase = 0.0;
    }

    static double run6(std::array<double, 6>& st, double a, double x) noexcept HL_NONBLOCKING {
        double v = x;
        for (int i = 0; i < 6; ++i) {
            const double y = -a * v + st[static_cast<std::size_t>(i)];
            st[static_cast<std::size_t>(i)] = v + a * y;
            v = y;
        }
        return v;
    }

    void process(double sampleRate, double mix, double rateHz, double feedback, double& ioL,
                 double& ioR) noexcept HL_NONBLOCKING {
        const double fs = std::max(8000.0, sampleRate);
        lfoPhase += std::clamp(rateHz, 0.02, 8.0) / fs;
        if (lfoPhase >= 1.0)
            lfoPhase -= 1.0;

        if (mix <= 1.0e-5)
            return;

        constexpr double kTwoPiD = 6.28318530717958647692;
        // Quadrature L/R stereo sweep across 180 Hz .. 4.2 kHz
        const double lfoL = 0.5 + 0.5 * std::sin(kTwoPiD * lfoPhase);
        const double lfoR = 0.5 + 0.5 * std::cos(kTwoPiD * lfoPhase);
        const double fL = 180.0 * std::exp2(4.6 * lfoL);
        const double fR = 180.0 * std::exp2(4.6 * lfoR);

        const double tL = std::tan(3.14159265358979323846 * std::min(fL, 0.42 * fs) / fs);
        const double tR = std::tan(3.14159265358979323846 * std::min(fR, 0.42 * fs) / fs);
        const double aL = (1.0 - tL) / (1.0 + tL);
        const double aR = (1.0 - tR) / (1.0 + tR);

        const double fb = std::clamp(feedback, -0.82, 0.82);
        const double wetL = run6(stL, aL, ioL + fb * fbL);
        const double wetR = run6(stR, aR, ioR + fb * fbR);
        fbL = std::tanh(wetL);
        fbR = std::tanh(wetR);

        const double m = std::clamp(mix, 0.0, 1.0);
        ioL = ioL * (1.0 - 0.5 * m) + wetL * (0.5 * m);
        ioR = ioR * (1.0 - 0.5 * m) + wetR * (0.5 * m);
    }
};

struct HadamardCrystalEcho {
    static constexpr int kMainBuf = 524288; // > 2.73 s @ 192 kHz so 1/1 synced & 1200 ms delays stay unclamped
    static constexpr int kMainMask = kMainBuf - 1;
    static constexpr int kDiffBuf = 8192; // Keeps all 8 prime diffusion taps distinct up to 192 kHz
    static constexpr int kDiffMask = kDiffBuf - 1;

    std::array<float, kMainBuf> mainL{};
    std::array<float, kMainBuf> mainR{};
    std::array<std::array<float, kDiffBuf>, 8> diff{};
    std::array<int, 8> diffWrite{};
    int mainWrite = 0;
    double dampL = 0.0;
    double dampR = 0.0;
    double smoothDelay = 0.0;
    bool delayInit = false;

    static constexpr std::array<int, 8> kDiffLens{173, 281, 419, 577, 733, 941, 1187, 1451};

    void reset() noexcept HL_NONBLOCKING {
        mainL.fill(0.0f);
        mainR.fill(0.0f);
        for (auto& d : diff)
            d.fill(0.0f);
        diffWrite.fill(0);
        mainWrite = 0;
        dampL = 0.0;
        dampR = 0.0;
        smoothDelay = 0.0;
        delayInit = false;
    }

    static double readMain(const std::array<float, kMainBuf>& buf, int wp, double delay) noexcept HL_NONBLOCKING {
        const double d = std::clamp(delay, 4.0, static_cast<double>(kMainBuf - 4));
        const int di = static_cast<int>(std::floor(d));
        const double f = d - static_cast<double>(di);
        const int i0 = (wp - di) & kMainMask;
        const int i1 = (wp - di - 1) & kMainMask;
        return (1.0 - f) * static_cast<double>(buf[static_cast<std::size_t>(i0)])
               + f * static_cast<double>(buf[static_cast<std::size_t>(i1)]);
    }

    void process(double sampleRate, double mix, double delaySec, double feedback, double diffusion, double damp,
                 double& ioL, double& ioR) noexcept HL_NONBLOCKING {
        const double fs = std::max(8000.0, sampleRate);
        const double targetDelay = std::clamp(delaySec * fs, 16.0, static_cast<double>(kMainBuf - 8));
        if (!delayInit) {
            smoothDelay = targetDelay;
            delayInit = true;
        } else {
            const double delayAlpha = 1.0 - std::exp(-1.0 / (0.0104 * fs));
            smoothDelay += delayAlpha * (targetDelay - smoothDelay);
        }

        // Read stereo ping-pong main delay taps (slight 1.00 : 0.75 stereo rhythm offset for wide space)
        const double tapL = readMain(mainL, mainWrite, smoothDelay);
        const double tapR = readMain(mainR, mainWrite, smoothDelay * 0.75);

        // 8-tap Hadamard orthogonal diffusion network
        std::array<double, 8> h{};
        const double srScale = fs / 48000.0;
        for (int i = 0; i < 8; ++i) {
            const int len = std::clamp(static_cast<int>(kDiffLens[static_cast<std::size_t>(i)] * srScale), 8,
                                       kDiffBuf - 4);
            const int wp = diffWrite[static_cast<std::size_t>(i)];
            const int rp = (wp - len) & kDiffMask;
            h[static_cast<std::size_t>(i)] = static_cast<double>(diff[static_cast<std::size_t>(i)][static_cast<std::size_t>(rp)]);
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
            diffWrite[static_cast<std::size_t>(i)] = (wp + 1) & kDiffMask;
        }

        const double cloudL = 0.5 * (h[0] + h[2] - h[4] + h[6]) * kInvSqrt8;
        const double cloudR = 0.5 * (h[1] - h[3] + h[5] + h[7]) * kInvSqrt8;
        const double wetL = tapL * (1.0 - 0.65 * diffAmt) + cloudL * (0.85 * diffAmt);
        const double wetR = tapR * (1.0 - 0.65 * diffAmt) + cloudR * (0.85 * diffAmt);

        // Sample-rate-invariant warm 1-pole damping in feedback path
        const double dampPole48 = 0.12 + 0.78 * std::clamp(damp, 0.0, 1.0);
        const double dampPole = std::pow(dampPole48, 48000.0 / fs);
        dampL = (1.0 - dampPole) * wetL + dampPole * dampL;
        dampR = (1.0 - dampPole) * wetR + dampPole * dampR;

        const double fb = std::clamp(feedback, 0.0, 0.90);
        // Cross-fed ping-pong write
        mainL[static_cast<std::size_t>(mainWrite)] = static_cast<float>(std::tanh(ioL + fb * dampR));
        mainR[static_cast<std::size_t>(mainWrite)] = static_cast<float>(std::tanh(ioR + fb * dampL));
        mainWrite = (mainWrite + 1) & kMainMask;

        const double m = std::clamp(mix, 0.0, 1.0);
        if (m > 1.0e-5) {
            ioL += wetL * m * 0.68;
            ioR += wetR * m * 0.68;
        }
    }
};

} // namespace hl
