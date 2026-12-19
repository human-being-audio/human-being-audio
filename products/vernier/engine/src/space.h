// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The effects after the voices: a three-phase ensemble, a tempo-synced dub delay whose repeats are filtered and
// gently saturated, and a shimmer room (an eight-line feedback delay network with an octave-up voice in its loop).
// Buffers are sized in prepare(); processing allocates nothing.
#pragma once

#include "vn/space_law.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/nonlinear_mod.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace vn {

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
        bufSize = nextPow2Clamped(need, 2048, 1 << 15);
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

struct DubDelay {
    std::vector<float> bufL;
    std::vector<float> bufR;
    int size = 0;
    int mask = 0;
    int writePos = 0;
    double sr = 48000.0;
    double delaySamples = 0.0;
    double slew = 0.001;
    double lpL = 0.0, lpR = 0.0, hpL = 0.0, hpR = 0.0;
    double lastTone = -1.0;
    double lpA = 0.5, hpA = 0.99;
    // Samples written before `validFrom` predate the last mute and read as silence.
    std::int64_t written = 0;
    std::int64_t validFrom = 0;
    bool muted = false;

    void prepare(double sampleRate) {
        sr = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, 8000.0, 768000.0);
        size = nextPow2Clamped(static_cast<int>(std::ceil(sr * kMaxSeconds)) + 8, 1 << 14, 1 << 23);
        mask = size - 1;
        bufL.assign(static_cast<std::size_t>(size), 0.0f);
        bufR.assign(static_cast<std::size_t>(size), 0.0f);
        // About 60 ms to follow a new delay time: a tempo change glides like tape instead of clicking.
        slew = 1.0 - std::exp(-1.0 / (0.06 * sr));
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        float* l = bufL.data();
        float* r = bufR.data();
        for (int i = 0; i < size; ++i) {
            l[i] = 0.0f;
            r[i] = 0.0f;
        }
        writePos = 0;
        delaySamples = 0.0;
        lpL = lpR = hpL = hpR = 0.0;
        lastTone = -1.0;
        written = 0;
        validFrom = 0;
        muted = false;
    }

    static constexpr double kMaxSeconds = 4.2;

    double read(const std::vector<float>& buf, double d) const noexcept HBA_NONBLOCKING {
        const double dd = std::clamp(d, 1.0, static_cast<double>(size - 4));
        const int di = static_cast<int>(dd);
        const double f = dd - static_cast<double>(di);
        const float* b = buf.data();
        const double a = written - di >= validFrom ? static_cast<double>(b[(writePos - di) & mask]) : 0.0;
        const double c = written - di - 1 >= validFrom ? static_cast<double>(b[(writePos - di - 1) & mask]) : 0.0;
        return a + (c - a) * f;
    }

    // mix 0..1 (added to the dry signal), seconds of delay, feedback 0..0.95, tone 0 (dark) .. 1 (bright).
    void process(double mix, double seconds, double feedback, double tone, bool pingPong, double& ioL,
                 double& ioR) noexcept HBA_NONBLOCKING {
        if (size == 0)
            return;
        const double target = std::clamp(seconds, 0.01, kMaxSeconds - 0.05) * sr;
        if (delaySamples <= 0.0)
            delaySamples = target;
        delaySamples += slew * (target - delaySamples);
        if (tone != lastTone) {
            lastTone = tone;
            const double t = std::clamp(tone, 0.0, 1.0);
            const double lpHz = 700.0 * std::exp2(3.9 * t);
            const double hpHz = 280.0 * std::exp2(-1.8 * t);
            lpA = 1.0 - std::exp(-hba::dsp::kTwoPi * lpHz / sr);
            hpA = 1.0 - std::exp(-hba::dsp::kTwoPi * hpHz / sr);
        }
        // Turned off, the line forgets its repeats: turned back up, it never replays old ones.
        const bool mute = !(mix > 1.0e-4);
        if (mute && !muted) {
            validFrom = written;
            lpL = lpR = hpL = hpR = 0.0;
        }
        muted = mute;
        const double rl = read(bufL, delaySamples);
        const double rr = read(bufR, delaySamples);
        lpL += lpA * (rl - lpL);
        lpR += lpA * (rr - lpR);
        hpL += hpA * (lpL - hpL);
        hpR += hpA * (lpR - hpR);
        const double wetL = lpL - hpL;
        const double wetR = lpR - hpR;
        const double fb = std::clamp(feedback, 0.0, space::kMaxDelayFeedback);
        const double satL = hba::dsp::EspBusSaturator::transfer(wetL * fb, 1.1, 0.12);
        const double satR = hba::dsp::EspBusSaturator::transfer(wetR * fb, 1.1, 0.12);
        double inL = 0.0;
        double inR = 0.0;
        if (!mute) {
            if (pingPong) {
                inL = 0.5 * (ioL + ioR) + satR;
                inR = satL;
            } else {
                inL = ioL + satL;
                inR = ioR + satR;
            }
        }
        bufL[static_cast<std::size_t>(writePos)] = static_cast<float>(inL);
        bufR[static_cast<std::size_t>(writePos)] = static_cast<float>(inR);
        writePos = (writePos + 1) & mask;
        ++written;
        const double m = std::clamp(mix, 0.0, 1.0);
        ioL += wetL * m;
        ioR += wetR * m;
    }
};

struct ShimmerRoom {
    static constexpr int kLines = 8;
    static constexpr int kDiffusers = 4;
    static constexpr std::array<double, kLines> kLineMs{29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.1, 79.3};
    static constexpr std::array<double, kDiffusers> kDiffMs{4.8, 3.6, 12.7, 9.3};

    std::vector<float> lineMem;
    std::vector<float> diffMem;
    std::vector<float> shiftMem;
    int lineSize = 0, lineMask = 0;
    int diffSize = 0, diffMask = 0;
    int shiftSize = 0, shiftMask = 0;
    int writePos = 0;
    double sr = 48000.0;
    std::array<double, kLines> damp{};
    std::array<double, kLines> lastOut{};
    double modPhase = 0.0;
    double shiftPhase = 0.0;
    double shiftWindow = 2048.0;
    double lastSize = -1.0, lastDamp = -1.0;
    std::array<double, kLines> lengths{};
    std::array<double, kLines> gains{};
    double dampA = 0.5;
    // Samples written before `validFrom` predate the last mute and read as silence.
    std::int64_t written = 0;
    std::int64_t validFrom = 0;
    bool muted = false;

    void prepare(double sampleRate) {
        sr = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, 8000.0, 768000.0);
        lineSize = nextPow2Clamped(static_cast<int>(std::ceil(sr * 0.130)) + 8, 1024, 1 << 18);
        lineMask = lineSize - 1;
        diffSize = nextPow2Clamped(static_cast<int>(std::ceil(sr * 0.014)) + 8, 256, 1 << 14);
        diffMask = diffSize - 1;
        shiftWindow = std::round(0.045 * sr);
        shiftSize = nextPow2Clamped(static_cast<int>(shiftWindow) + 8, 1024, 1 << 16);
        shiftMask = shiftSize - 1;
        lineMem.assign(static_cast<std::size_t>(kLines * lineSize), 0.0f);
        diffMem.assign(static_cast<std::size_t>(kDiffusers * diffSize), 0.0f);
        shiftMem.assign(static_cast<std::size_t>(shiftSize), 0.0f);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& v : lineMem)
            v = 0.0f;
        for (auto& v : diffMem)
            v = 0.0f;
        for (auto& v : shiftMem)
            v = 0.0f;
        writePos = 0;
        for (int i = 0; i < kLines; ++i) {
            damp[static_cast<std::size_t>(i)] = 0.0;
            lastOut[static_cast<std::size_t>(i)] = 0.0;
        }
        modPhase = 0.0;
        shiftPhase = 0.0;
        lastSize = -1.0;
        lastDamp = -1.0;
        written = 0;
        validFrom = 0;
        muted = false;
    }

    // How long the room rings at `size` (0..1), seconds to fall 60 dB.
    static double decaySeconds(double size) noexcept HBA_NONBLOCKING { return space::roomDecaySeconds(size); }

    double tap(int line, double delay) const noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delay, 1.0, static_cast<double>(lineSize - 4));
        const int di = static_cast<int>(d);
        const double f = d - static_cast<double>(di);
        const float* b = lineMem.data() + static_cast<std::size_t>(line) * static_cast<std::size_t>(lineSize);
        const double a = written - di >= validFrom ? static_cast<double>(b[(writePos - di) & lineMask]) : 0.0;
        const double c = written - di - 1 >= validFrom ? static_cast<double>(b[(writePos - di - 1) & lineMask]) : 0.0;
        return a + (c - a) * f;
    }

    double shiftRead(double delay) const noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delay, 1.0, static_cast<double>(shiftSize - 4));
        const int di = static_cast<int>(d);
        const double f = d - static_cast<double>(di);
        const double a = written - di >= validFrom
                             ? static_cast<double>(shiftMem[static_cast<std::size_t>((writePos - di) & shiftMask)])
                             : 0.0;
        const double c = written - di - 1 >= validFrom
                             ? static_cast<double>(shiftMem[static_cast<std::size_t>((writePos - di - 1) & shiftMask)])
                             : 0.0;
        return a + (c - a) * f;
    }

    void process(double mix, double size, double shimmer, double dampAmt, double& ioL,
                 double& ioR) noexcept HBA_NONBLOCKING {
        if (lineSize == 0)
            return;
        if (size != lastSize || dampAmt != lastDamp) {
            lastSize = size;
            lastDamp = dampAmt;
            const double scale = 0.45 + 1.1 * std::clamp(size, 0.0, 1.0);
            const double rt = decaySeconds(size);
            for (int i = 0; i < kLines; ++i) {
                const double len = kLineMs[static_cast<std::size_t>(i)] * 0.001 * scale * sr;
                lengths[static_cast<std::size_t>(i)] = len;
                gains[static_cast<std::size_t>(i)] = std::pow(10.0, -3.0 * len / (rt * sr));
            }
            const double hz = 12000.0 * std::exp2(-4.5 * std::clamp(dampAmt, 0.0, 1.0));
            dampA = 1.0 - std::exp(-hba::dsp::kTwoPi * std::min(hz, 0.45 * sr) / sr);
        }
        const double m = std::clamp(mix, 0.0, 1.0);
        // Turned off, the room forgets its tail: turned back up, it starts empty.
        const bool mute = !(m > 1.0e-4);
        if (mute && !muted) {
            validFrom = written;
            for (int i = 0; i < kLines; ++i) {
                damp[static_cast<std::size_t>(i)] = 0.0;
                lastOut[static_cast<std::size_t>(i)] = 0.0;
            }
        }
        muted = mute;
        const double inMono = mute ? 0.0 : 0.5 * (ioL + ioR);

        // Input diffusion: four short allpasses smear the attack into a wash.
        double x = inMono;
        for (int d = 0; d < kDiffusers; ++d) {
            float* b = diffMem.data() + static_cast<std::size_t>(d) * static_cast<std::size_t>(diffSize);
            const int len =
                std::clamp(static_cast<int>(kDiffMs[static_cast<std::size_t>(d)] * 0.001 * sr), 1, diffSize - 2);
            const double delayed =
                written - len >= validFrom ? static_cast<double>(b[(writePos - len) & diffMask]) : 0.0;
            const double g = 0.62;
            const double v = x + g * delayed;
            b[writePos & diffMask] = static_cast<float>(v);
            x = delayed - g * v;
        }

        modPhase += 1.0 / sr;
        if (modPhase > 1000.0)
            modPhase -= 1000.0;
        const double modA = 0.0004 * sr * std::sin(hba::dsp::kTwoPi * 0.31 * modPhase);
        const double modB = 0.0004 * sr * std::sin(hba::dsp::kTwoPi * 0.47 * modPhase + 1.3);

        std::array<double, kLines> v{};
        for (int i = 0; i < kLines; ++i) {
            const double extra = (i == 0) ? modA : ((i == 5) ? modB : 0.0);
            const double out = tap(i, lengths[static_cast<std::size_t>(i)] + extra);
            auto& dz = damp[static_cast<std::size_t>(i)];
            dz += dampA * (out - dz);
            lastOut[static_cast<std::size_t>(i)] = dz;
            v[static_cast<std::size_t>(i)] = dz * gains[static_cast<std::size_t>(i)];
        }
        // Eight-point Hadamard mix (normalised), so energy is conserved and every line feeds every other.
        for (int h = 1; h < kLines; h <<= 1) {
            for (int i = 0; i < kLines; i += h << 1) {
                for (int j = i; j < i + h; ++j) {
                    const double a = v[static_cast<std::size_t>(j)];
                    const double b = v[static_cast<std::size_t>(j + h)];
                    v[static_cast<std::size_t>(j)] = a + b;
                    v[static_cast<std::size_t>(j + h)] = a - b;
                }
            }
        }
        constexpr double kNorm = 0.35355339059327373; // 1 / sqrt(8)
        double mode = 0.0;
        for (int i = 0; i < kLines; ++i) {
            v[static_cast<std::size_t>(i)] *= kNorm;
            mode += v[static_cast<std::size_t>(i)] * ((i & 1) ? -kNorm : kNorm);
        }

        // The octave-up voice: two read heads half a window apart, each faded in and out (sin^2 + cos^2 = 1), so
        // it is never louder than what went in. It takes the place of a share of one recirculating mode (the
        // alternating one) rather than adding to it, so the loop gains nothing and the room still decays.
        shiftMem[static_cast<std::size_t>(writePos & shiftMask)] = static_cast<float>(mode);
        shiftPhase += 1.0 / shiftWindow;
        shiftPhase -= std::floor(shiftPhase);
        const double p2 = shiftPhase + 0.5 - std::floor(shiftPhase + 0.5);
        const double w1 = std::sin(hba::dsp::kPi * shiftPhase);
        const double w2 = std::sin(hba::dsp::kPi * p2);
        const double up = w1 * w1 * shiftRead(shiftWindow * (1.0 - shiftPhase) + 2.0) +
                          w2 * w2 * shiftRead(shiftWindow * (1.0 - p2) + 2.0);
        const double swap = std::clamp(shimmer, 0.0, 1.0) * (up - mode) * kNorm;

        for (int i = 0; i < kLines; ++i) {
            float* b = lineMem.data() + static_cast<std::size_t>(i) * static_cast<std::size_t>(lineSize);
            const double sign = (i & 1) ? -1.0 : 1.0;
            const double in = v[static_cast<std::size_t>(i)] + sign * (swap + 0.5 * x);
            b[writePos & lineMask] = static_cast<float>(hba::dsp::softS1Limit(in, 2.5));
        }
        writePos = (writePos + 1) & 0x3fffffff;
        ++written;

        const auto& o = lastOut;
        const double wetL = 0.42 * (o[0] - o[2] + o[4] - o[6]);
        const double wetR = 0.42 * (o[1] - o[3] + o[5] - o[7]);
        const double dryG = std::cos(0.5 * hba::dsp::kPi * m * 0.7);
        const double wetG = std::sin(0.5 * hba::dsp::kPi * m);
        ioL = ioL * dryG + wetL * wetG;
        ioR = ioR * dryG + wetR * wetG;
    }
};

} // namespace vn
