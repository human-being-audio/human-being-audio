// SPDX-License-Identifier: GPL-3.0-or-later
// Stereo output effects:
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

namespace hba::dsp {

inline int nextPow2Clamped(int needed, int lo, int hi) noexcept {
    int p = lo;
    while (p < needed && p < hi)
        p <<= 1;
    return std::clamp(p, lo, hi);
}

// The chorus's 30 ms and the echo's longest diffusion line at 768 kHz, the highest rate prepare() takes.
inline constexpr int kMostSamples = 1 << 15;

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
        bufSize = nextPow2Clamped(need, 2048, kMostSamples);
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
    static constexpr double kRightTime = 0.75;
    static constexpr double kReturnGain = 0.68;
    static constexpr double kDirectFade = 0.65;
    struct Tap {
        std::vector<float> data;
        int cursor = 0;

        int size() const noexcept HBA_NONBLOCKING { return static_cast<int>(data.size()); }
        void push(double sample) noexcept HBA_NONBLOCKING {
            data[static_cast<std::size_t>(cursor)] = static_cast<float>(sample);
            if (++cursor == size())
                cursor = 0;
        }

        double read(double delay, int available) const noexcept HBA_NONBLOCKING {
            const int whole = static_cast<int>(std::floor(delay));
            if (whole > available)
                return 0.;
            const double f = delay - whole;
            const int first = cursor >= whole ? cursor - whole : cursor - whole + size();
            const int second = first > 0 ? first - 1 : size() - 1;
            const double older = whole == available ? 0. : data[static_cast<std::size_t>(second)];
            return (1. - f) * data[static_cast<std::size_t>(first)] + f * older;
        }
    };
    Tap mainL, mainR;
    std::array<std::vector<float>, 8> diff;
    int diffSize = 0;
    int diffMask = 0;
    std::array<int, 8> diffWrite{};
    int history = 0;
    double dampL = 0.0;
    double dampR = 0.0;
    double smoothDelay = 0.0;
    double cachedSr = 48000.0;
    double delayAlpha = 0.002;
    double lastDamp = -1.0;
    double lastDampSr = -1.0;
    double cachedDampPole = 0.4;

    static constexpr std::array<int, 8> kDiffLens{173, 281, 419, 577, 733, 941, 1187, 1451};

    // `requested`, or the most feedback with which the repeats still die away. At high Diffusion the cloud adds to the
    // direct return, so the loop's gain passes one before Feedback does. The tables are the lowest feedback at which
    // the loop grows, by tenths of Damp, over every delay from 44.1 to 192 kHz.
    static double decayingFeedback(double requested, double diffusion, double damp) noexcept HBA_NONBLOCKING {
        constexpr double kMargin = 0.99;
        constexpr double kNearlyFull = 0.875; // below it the limit is over 0.90, the most that process() takes
        constexpr std::array<double, 11> kLimitNearlyFull{0.908, 0.914, 0.924, 0.938, 0.940, 0.942,
                                                          0.944, 0.949, 0.961, 0.993, 1.080};
        constexpr std::array<double, 11> kLimitFull{0.785, 0.790, 0.798, 0.810, 0.827, 0.828,
                                                    0.830, 0.835, 0.844, 0.871, 0.960};
        const double tenths = 10.0 * std::clamp(damp, 0.0, 1.0);
        const auto i = std::min(static_cast<std::size_t>(tenths), kLimitFull.size() - 2);
        const double part = tenths - static_cast<double>(i);
        const double nearlyFull = kLimitNearlyFull[i] + part * (kLimitNearlyFull[i + 1] - kLimitNearlyFull[i]);
        const double full = kLimitFull[i] + part * (kLimitFull[i + 1] - kLimitFull[i]);
        const double toFull = (std::clamp(diffusion, 0.0, 1.0) - kNearlyFull) / (1.0 - kNearlyFull);
        return std::min(requested, kMargin * (nearlyFull + toFull * (full - nearlyFull)));
    }

    // How long the echo sounds once its input stops, to -60 dB: the tap's own repeats, or the cloud's where those die
    // away more slowly, then the cloud ringing out alone. It is longest at the most Diffusion and the least Damp.
    static double tailSeconds(double delaySeconds, double feedback, double diffusion,
                              double damp) noexcept HBA_NONBLOCKING {
        // What each repeat keeps of the last where the feedback is at the most that decays, for a note on the loop's
        // slowest mode. Most notes die away several times sooner, but which do turns on the delay and the sample rate.
        constexpr double kSlowest = 0.99;
        const auto repeats = [](double kept) noexcept { return kept > 0.0 ? std::ceil(-3.0 / std::log10(kept)) : 0.0; };
        const double depth = std::clamp(diffusion, 0.0, 1.0);
        const double cloudSeconds = depth > 0.0 ? kDiffLens.back() / 48000.0 : 0.0;
        const double direct = std::clamp(feedback, 0.0, 0.90);
        const double cloud = std::min(kSlowest, direct / decayingFeedback(2.0, depth, damp));
        return std::max(delaySeconds * (1.0 + repeats(direct)),
                        (delaySeconds + cloudSeconds) * (1.0 + repeats(cloud))) +
               cloudSeconds * repeats(0.62 * depth);
    }

    void prepare(double sampleRate) {
        const double fs = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, 8000.0, 768000.0);
        cachedSr = fs;
        delayAlpha = 1.0 - std::exp(-1.0 / (0.0104 * fs));
        lastDamp = -1.0;
        lastDampSr = -1.0;
        // One whole note at 20 BPM. Size the two taps independently to avoid
        // padding both to a power of two, especially at high sample rates.
        constexpr double longest = 4. * 60. / 20.;
        mainL.data.assign(static_cast<std::size_t>(std::ceil(fs * longest)) + 8, 0.f);
        mainR.data.assign(static_cast<std::size_t>(std::ceil(fs * longest * kRightTime)) + 8, 0.f);

        const int needDiff = static_cast<int>(std::ceil(1500.0 * fs / 48000.0)) + 16;
        diffSize = nextPow2Clamped(needDiff, 2048, kMostSamples);
        diffMask = diffSize - 1;
        for (auto& d : diff)
            d.assign(static_cast<std::size_t>(diffSize), 0.0f);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        // Every tap checks its age, so one mute invalidates even the oldest
        // samples immediately without touching megabytes on the audio thread.
        history = 0;
        mainL.cursor = mainR.cursor = 0;
        for (auto& position : diffWrite)
            position = 0;
        dampL = dampR = 0.;
        smoothDelay = 0.;
    }

    void process(double sampleRate, double mix, double delaySec, double feedback, double diffusion, double damp,
                 double& ioL, double& ioR) noexcept HBA_NONBLOCKING {
        if (mainL.size() < 64 || diffSize < 64)
            return;
        const double m = std::clamp(mix, 0.0, 1.0);
        if (m <= 1.0e-5) {
            if (history > 0)
                reset();
            return;
        }

        const double fs = std::max(8000.0, sampleRate);
        if (fs != cachedSr) {
            cachedSr = fs;
            delayAlpha = 1.0 - std::exp(-1.0 / (0.0104 * fs));
        }
        const double targetDelay = std::clamp(delaySec * fs, 16.0, static_cast<double>(mainL.size() - 8));
        if (history == 0) {
            smoothDelay = targetDelay;
        } else {
            smoothDelay += delayAlpha * (targetDelay - smoothDelay);
        }

        // Read stereo ping-pong main delay taps (slight 1.00 : 0.75 stereo rhythm offset for wide space)
        const double tapL = mainL.read(smoothDelay, history);
        const double tapR = mainR.read(smoothDelay * kRightTime, history);

        // 8-tap Hadamard orthogonal diffusion network
        std::array<double, 8> h{};
        const double srScale = fs / 48000.0;
        for (int i = 0; i < 8; ++i) {
            const int len =
                std::clamp(static_cast<int>(kDiffLens[static_cast<std::size_t>(i)] * srScale), 8, diffSize - 4);
            if (len > history)
                continue;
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
        const double wetL = tapL * (1.0 - kDirectFade * diffAmt) + cloudL * (0.85 * diffAmt);
        const double wetR = tapR * (1.0 - kDirectFade * diffAmt) + cloudR * (0.85 * diffAmt);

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
        mainL.push(std::tanh(ioL + fb * dampR));
        mainR.push(std::tanh(ioR + fb * dampL));
        history = std::min(history + 1, mainL.size());

        ioL += wetL * m * kReturnGain;
        ioR += wetR * m * kReturnGain;
    }
};

} // namespace hba::dsp
