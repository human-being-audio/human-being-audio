// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux Master Tone Bus, Hertzian Stick Exciter, ADAA1 Console Drive,
// Authentic Vintage 12-Bit Filtered DAC Crunch & Studio Overhead Room.
#pragma once

#include "ss/dsp_law.h"

#include <hba/dsp/last_value.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ss::dsp {

// Exact Cytomic TPT SVF High-Pass Filter (matches ss::law::svfHighpassResponse to <= 0.01 dB!).
struct TptHighpass {
    double ic1eq = 0.0;
    double ic2eq = 0.0;
    hba::dsp::LastTan warp{};

    void reset() noexcept HBA_NONBLOCKING {
        ic1eq = 0.0;
        ic2eq = 0.0;
    }

    double tick(double x, double cutoffHz, double res01, double fs) noexcept HBA_NONBLOCKING {
        const double fc = std::clamp(cutoffHz, 20.0, fs * 0.44);
        const double r = std::clamp(res01, 0.0, 0.92);
        const double q = 0.70710678 / std::max(0.12, 1.0 - 0.86 * r);
        const double g = warp(law::kPi * fc / fs);
        const double k = 1.0 / q;
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        const double v3 = x - ic2eq;
        const double v1 = a1 * ic1eq + a2 * v3;
        const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0 * v1 - ic1eq;
        ic2eq = 2.0 * v2 - ic2eq;
        return x - k * v1 - v2;
    }
};

// Clean 2-pole TPT Low-Pass Filter for vintage 12-bit DAC anti-imaging reconstruction.
struct TptLowpass {
    double ic1eq = 0.0;
    double ic2eq = 0.0;
    hba::dsp::LastTan warp{};

    void reset() noexcept HBA_NONBLOCKING {
        ic1eq = 0.0;
        ic2eq = 0.0;
    }

    double tick(double x, double cutoffHz, double q, double fs) noexcept HBA_NONBLOCKING {
        const double fc = std::clamp(cutoffHz, 800.0, fs * 0.44);
        const double qSafe = std::clamp(q, 0.5, 2.5);
        const double g = warp(law::kPi * fc / fs);
        const double k = 1.0 / qSafe;
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        const double v3 = x - ic2eq;
        const double v1 = a1 * ic1eq + a2 * v3;
        const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0 * v1 - ic1eq;
        ic2eq = 2.0 * v2 - ic2eq;
        return v2;
    }
};

// Exact 1-Pole Bilinear Shelving Tilt EQ pivoted at 2.2 kHz (matches ss::law::tiltResponse to <= 0.01 dB!).
struct ShelvingTilt {
    double s = 0.0;
    hba::dsp::LastTan warp{};
    hba::dsp::LastValue<> highGain{};

    void reset() noexcept HBA_NONBLOCKING { s = 0.0; }

    double tick(double x, double tilt, double fs) noexcept HBA_NONBLOCKING {
        const double t = std::clamp(tilt, -1.0, 1.0);
        constexpr double kPivotHz = 2200.0;
        const double g = warp(law::kPi * std::min(kPivotHz, fs * 0.40) / fs);
        const double a = g / (1.0 + g);
        const double v = (x - s) * a;
        const double lp = v + s;
        s = lp + v;
        if (std::abs(t) < 1.0e-6)
            return x;
        const double hp = x - lp;
        const double hiGain =
            highGain([](double at) noexcept HBA_NONBLOCKING { return std::pow(10.0, (at * 7.5) / 20.0); }, t);
        const double loGain = 1.0 / hiGain;
        return loGain * lp + hiGain * hp;
    }
};

// ADAA1 Console / Tape Drive (matches ss::law::consoleTransfer / consoleAntiderivative1!).
struct AdaaConsoleDrive {
    double xPrev = 0.0;
    double f1Prev = 0.0;
    bool primed = false;

    void reset() noexcept HBA_NONBLOCKING {
        xPrev = 0.0;
        f1Prev = 0.0;
        primed = false;
    }

    double tick(double in, double drive01) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(drive01, 0.0, 1.0);
        if (d < 1.0e-4) {
            primed = false;
            return in;
        }
        // Musical headroom-preserving curve: 0..35% gives silky studio warmth, 65..100% saturates boldly!
        const double g = law::consoleDriveGain(d);
        const double x = std::clamp(in * g, -18.0, 18.0);
        const double f1 = law::consoleAntiderivative1(x);
        double y = 0.0;
        if (!primed) {
            y = law::consoleTransfer(x);
            primed = true;
        } else {
            const double dx = x - xPrev;
            if (std::abs(dx) < 1.0e-6)
                y = law::consoleTransfer(0.5 * (x + xPrev));
            else
                y = (f1 - f1Prev) / dx;
        }
        xPrev = x;
        f1Prev = f1;
        // Compensate drive gain smoothly so Drive adds harmonic polish without jumping RMS
        const double comp = 1.0 / (1.0 + 0.72 * d);
        const double wet = d * d * 0.55 + d * 0.45;
        return in * (1.0 - wet) + y * comp * wet;
    }
};

// Physical Hertzian Stick Tip Impact Exciter (Wood Tip, Nylon Tip, Brush Wire, Rod Click, Rim Clack)
struct StickExciter {
    double contactPhase = 1.0;
    double contactAmp = 0.0;
    double lp = 0.0;
    double ringRe = 0.0;
    double ringIm = 0.0;
    double brushEnv = 0.0;
    std::uint32_t rng = 0x19a5e3c1u;

    void reset(std::uint32_t seed = 0x19a5e3c1u) noexcept HBA_NONBLOCKING {
        contactPhase = 1.0;
        contactAmp = 0.0;
        lp = 0.0;
        ringRe = 0.0;
        ringIm = 0.0;
        brushEnv = 0.0;
        rng = seed ? seed : 0x19a5e3c1u;
    }

    double nextWhite() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<double>(rng >> 8) * (1.0 / 8388608.0)) - 1.0;
    }

    void strike(StickType type, double vel, double hardness) noexcept HBA_NONBLOCKING {
        const double v = std::clamp(vel, 0.05, 1.0);
        contactPhase = 0.0;
        contactAmp = v;
        ringRe = v * (type == StickType::nylonTip ? 0.88 : (type == StickType::rimClack ? 1.05 : 0.68));
        ringIm = 0.0;
        brushEnv = (type == StickType::brushWire) ? v : (v * 0.12 * hardness);
    }

    struct Turn {
        double c = 1.0, s = 0.0;
    };
    hba::dsp::LastExp brushDecay{}, noisePole{};
    hba::dsp::LastValue<2, Turn> ring{};

    double tick(double fs, StickType type, double hardness) noexcept HBA_NONBLOCKING {
        if (contactPhase >= 1.0 && brushEnv < 1.0e-5 && (ringRe * ringRe + ringIm * ringIm) < 1.0e-10)
            return 0.0;
        const double safeFs = std::max(fs, 8000.0);
        const double invFs = 1.0 / safeFs;
        const double h = std::clamp(hardness, 0.0, 1.0);

        // Realistic Hertzian stick-on-bronze contact duration & natural tip ping frequency
        double clickHz = 3400.0;
        double contactMs = 1.1;
        double ringMs = 2.6;
        switch (type) {
        case StickType::woodTip:
            clickHz = 2600.0 + 3200.0 * h;
            contactMs = 1.35 - 0.55 * h;
            ringMs = 2.8;
            break;
        case StickType::nylonTip:
            clickHz = 4800.0 + 4800.0 * h;
            contactMs = 0.72 - 0.28 * h;
            ringMs = 2.1;
            break;
        case StickType::brushWire:
            clickHz = 6000.0 + 4200.0 * h;
            contactMs = 6.5 - 2.5 * h;
            ringMs = 3.2;
            break;
        case StickType::rodClick:
            clickHz = 3800.0 + 3600.0 * h;
            contactMs = 1.15;
            ringMs = 4.2;
            break;
        case StickType::rimClack:
        default:
            clickHz = 1900.0 + 2400.0 * h;
            contactMs = 1.6;
            ringMs = 6.0;
            break;
        }

        double hertzEnv = 0.0;
        if (contactPhase < 1.0) {
            contactPhase = std::min(1.0, contactPhase + invFs / std::max(0.00025, contactMs * 0.001));
            const double s = std::sin(law::kPi * contactPhase);
            hertzEnv = contactAmp * s * std::sqrt(std::max(0.0, s)); // Physical Hertzian sin^(3/2) contact law!
        }
        const double brushTau = (type == StickType::brushWire) ? 0.072 : 0.020;
        brushEnv *= brushDecay(-invFs / brushTau);

        const double w = law::kTwoPi * std::min(clickHz, safeFs * 0.42) * invFs;
        const auto& turn = ring(
            [](double at, double decay) noexcept HBA_NONBLOCKING {
                const double r = std::exp(decay);
                return Turn{std::cos(at) * r, std::sin(at) * r};
            },
            w, -invFs / std::max(0.0006, ringMs * 0.001));
        const double c = turn.c;
        const double s = turn.s;
        const double nRe = c * ringRe - s * ringIm;
        const double nIm = s * ringRe + c * ringIm;
        ringRe = nRe;
        ringIm = nIm;

        const double white = nextWhite() * hba::dsp::noiseRateScale(safeFs);
        const double lpG = 1.0 - noisePole(-law::kTwoPi * (2600.0 + 10500.0 * h) * invFs);
        lp += lpG * (white - lp);
        const double noiseSnap =
            (type == StickType::brushWire) ? (white - lp * 0.72) * brushEnv * 0.48 : lp * hertzEnv * 0.72;
        const double ringW = (type == StickType::brushWire) ? 0.16 : 0.54;
        return ringRe * ringW + noiseSnap * 0.78;
    }
};

// Modulated 4-Line Unitary Hadamard Studio Overhead Drum Room (with 2-stage input diffusion, 180 Hz HPF & 0% idle
// sleep!)
struct OverheadRoom {
    // The longest line and diffuser at size 1 and 192 kHz.
    static constexpr int kMaxDelay = 8640;
    static constexpr int kMaxAp = 936;

    std::array<std::array<double, kMaxAp>, 2> apL{};
    std::array<std::array<double, kMaxAp>, 2> apR{};
    std::array<int, 2> apIdxL{};
    struct Blend {
        double dry = 1.0, wet = 0.0;
    };
    hba::dsp::LastExp dampPole{}, highpassPole{};
    hba::dsp::LastValue<1, Blend> balance{};
    std::array<int, 2> apIdxR{};

    std::array<std::array<double, kMaxDelay>, 4> fdn{};
    std::array<int, 4> fdnIdx{};
    std::array<double, 4> dampLp{};
    double hpL = 0.0;
    double hpR = 0.0;
    double modPhase = 0.0;
    double activeEnergy = 0.0;
    double energyHold = 0.9994;

    void prepare(double fs) noexcept HBA_NONBLOCKING { energyHold = std::pow(0.9994, 48000.0 / fs); }

    void reset() noexcept HBA_NONBLOCKING {
        for (int s = 0; s < 2; ++s) {
            for (int i = 0; i < kMaxAp; ++i) {
                apL[static_cast<std::size_t>(s)][static_cast<std::size_t>(i)] = 0.0;
                apR[static_cast<std::size_t>(s)][static_cast<std::size_t>(i)] = 0.0;
            }
            apIdxL[static_cast<std::size_t>(s)] = 0;
            apIdxR[static_cast<std::size_t>(s)] = 0;
        }
        for (int k = 0; k < 4; ++k) {
            for (int i = 0; i < kMaxDelay; ++i)
                fdn[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)] = 0.0;
            fdnIdx[static_cast<std::size_t>(k)] = 0;
            dampLp[static_cast<std::size_t>(k)] = 0.0;
        }
        hpL = 0.0;
        hpR = 0.0;
        modPhase = 0.0;
        activeEnergy = 0.0;
    }

    static double readInterp(const std::array<double, kMaxDelay>& buf, int writePos,
                             double delaySamples) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delaySamples, 1.0, static_cast<double>(kMaxDelay - 3));
        const int dInt = static_cast<int>(d);
        const double frac = d - static_cast<double>(dInt);
        int i0 = writePos - dInt;
        if (i0 < 0)
            i0 += kMaxDelay;
        int i1 = i0 - 1;
        if (i1 < 0)
            i1 += kMaxDelay;
        return buf[static_cast<std::size_t>(i0)] * (1.0 - frac) + buf[static_cast<std::size_t>(i1)] * frac;
    }

    void process(double& ioL, double& ioR, double mix, double size01, double fs) noexcept HBA_NONBLOCKING {
        const double inE = std::abs(ioL) + std::abs(ioR);
        activeEnergy = std::max(activeEnergy * energyHold, inE);
        if (mix < 1.0e-4 || activeEnergy < 1.0e-7)
            return;

        const double safeFs = std::max(fs, 8000.0);
        const double scale = safeFs / 48000.0;
        const double sz = std::clamp(size01, 0.0, 1.0);

        // 2-stage stereo Schroeder input allpass diffusion so transient hi-hats never comb-flutter!
        constexpr std::array<int, 2> kApLenL{89, 211};
        constexpr std::array<int, 2> kApLenR{103, 233};
        double dL = ioL;
        double dR = ioR;
        for (int st = 0; st < 2; ++st) {
            const auto us = static_cast<std::size_t>(st);
            const int lenL = std::clamp(static_cast<int>(kApLenL[us] * scale), 8, kMaxAp - 2);
            const int lenR = std::clamp(static_cast<int>(kApLenR[us] * scale), 8, kMaxAp - 2);
            const double g = (st == 0) ? 0.56 : 0.48;
            const int pL = apIdxL[us];
            const double zL = apL[us][static_cast<std::size_t>(pL)];
            const double wL = dL + g * zL;
            apL[us][static_cast<std::size_t>(pL)] = wL;
            dL = zL - g * wL;
            apIdxL[us] = (pL + 1) % lenL;

            const int pR = apIdxR[us];
            const double zR = apR[us][static_cast<std::size_t>(pR)];
            const double wR = dR + g * zR;
            apR[us][static_cast<std::size_t>(pR)] = wR;
            dR = zR - g * wR;
            apIdxR[us] = (pR + 1) % lenR;
        }

        // Quadrature modulation on 4 coprime studio-booth overhead lines (6 ms..42 ms)
        modPhase += 0.37 / safeFs;
        if (modPhase >= 1.0)
            modPhase -= 1.0;
        const double mSin = std::sin(law::kTwoPi * modPhase);
        const double mCos = std::cos(law::kTwoPi * modPhase);
        const double modDepth = (0.00028 * safeFs) * (0.4 + 0.6 * sz);
        constexpr std::array<double, 4> kBaseMs{6.7, 10.9, 15.7, 22.3};
        const double sizeMult = 0.55 + 1.45 * sz;
        const double fb = 0.24 + 0.54 * sz;
        const double dampG = 1.0 - dampPole(-law::kTwoPi * (3800.0 + 6200.0 * (1.0 - sz * 0.5)) / safeFs);

        std::array<double, 4> r{};
        for (int k = 0; k < 4; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const double mod = (k == 0 ? mSin : (k == 1 ? mCos : (k == 2 ? -mSin : -mCos))) * modDepth;
            const double dSamp = kBaseMs[uk] * 0.001 * safeFs * sizeMult + mod;
            double v = readInterp(fdn[uk], fdnIdx[uk], dSamp);
            dampLp[uk] += dampG * (v - dampLp[uk]);
            r[uk] = dampLp[uk];
        }

        activeEnergy = std::max(activeEnergy, std::abs(r[0]) + std::abs(r[1]) + std::abs(r[2]) + std::abs(r[3]));

        // Exact 4x4 unitary Sylvester-Hadamard mixing matrix (0.5 * H4)
        const double h0 = 0.5 * (r[0] + r[1] + r[2] + r[3]);
        const double h1 = 0.5 * (r[0] - r[1] + r[2] - r[3]);
        const double h2 = 0.5 * (r[0] + r[1] - r[2] - r[3]);
        const double h3 = 0.5 * (r[0] - r[1] - r[2] + r[3]);

        const std::array<double, 4> inTap{dL * 0.55, dR * 0.55, dL * 0.45, dR * 0.45};
        const std::array<double, 4> mixed{h0, h1, h2, h3};
        for (int k = 0; k < 4; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            fdn[uk][static_cast<std::size_t>(fdnIdx[uk])] = inTap[uk] + mixed[uk] * fb;
            fdnIdx[uk] = (fdnIdx[uk] + 1) % kMaxDelay;
        }

        // 180 Hz room wet HPF keeps studio drum overheads crisp and mud-free!
        const double wetRawL = 0.58 * (r[0] + r[2]) + 0.24 * (r[1] - r[3]);
        const double wetRawR = 0.58 * (r[1] + r[3]) + 0.24 * (r[2] - r[0]);
        const double hpG = 1.0 - highpassPole(-law::kTwoPi * 180.0 / safeFs);
        hpL += hpG * (wetRawL - hpL);
        hpR += hpG * (wetRawR - hpR);
        const double wetL = wetRawL - hpL;
        const double wetR = wetRawR - hpR;

        const double m = std::clamp(mix, 0.0, 1.0);
        const auto& blend = balance(
            [](double at) noexcept HBA_NONBLOCKING {
                return Blend{std::cos(at * 0.5 * law::kPi * 0.72), std::sin(at * 0.5 * law::kPi)};
            },
            m);
        const double dry = blend.dry;
        const double wet = blend.wet;
        ioL = ioL * dry + wetL * wet * 0.78;
        ioR = ioR * dry + wetR * wet * 0.78;
    }
};

// Authentic Vintage 12-Bit Drum-Sampler DAC: Pre-Alias LPF + TPDF Dithered Quantizer + Variable Clock + 2-Pole
// Reconstruction LPF!
struct VintageClockCrunch {
    double preLpL = 0.0;
    double preLpR = 0.0;
    double holdL = 0.0;
    double holdR = 0.0;
    double phase = 0.0;
    hba::dsp::LastValue<> clockHz{};
    hba::dsp::LastExp prePole{};
    TptLowpass reconL{};
    TptLowpass reconR{};
    std::uint32_t rng = 0x91e10da5u;

    void reset() noexcept HBA_NONBLOCKING {
        preLpL = 0.0;
        preLpR = 0.0;
        holdL = 0.0;
        holdR = 0.0;
        phase = 0.0;
        reconL.reset();
        reconR.reset();
        rng = 0x91e10da5u;
    }

    double nextTri() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        const double u1 = static_cast<double>(rng >> 8) * (1.0 / 16777216.0);
        rng = rng * 1664525u + 1013904223u;
        const double u2 = static_cast<double>(rng >> 8) * (1.0 / 16777216.0);
        return u1 - u2; // Triangular PDF dither in [-1, 1]
    }

    void process(double& ioL, double& ioR, double crunch01, double fs) noexcept HBA_NONBLOCKING {
        const double c = std::clamp(crunch01, 0.0, 1.0);
        if (c < 1.0e-4)
            return;
        const double safeFs = std::max(fs, 8000.0);
        // Classic vintage sampler clock 44.1 kHz -> 12.0 kHz with gentle analog input anti-alias LPF
        // (eliminates harsh 8-bit foldback aliasing on airy shakers & cymbals while keeping warm 12-bit punch!)
        const double targetClock =
            clockHz([](double at) noexcept HBA_NONBLOCKING { return 44100.0 * std::pow(12000.0 / 44100.0, at); }, c);
        const double preHz = std::clamp(targetClock * 0.80, 5200.0, safeFs * 0.44);
        const double preA = 1.0 - prePole(-law::kTwoPi * preHz / safeFs);
        preLpL += preA * (ioL - preLpL);
        preLpR += preA * (ioR - preLpR);

        const double inc = std::clamp(targetClock / safeFs, 0.05, 1.0);
        phase += inc;
        if (phase >= 1.0) {
            phase -= std::floor(phase);
            // Smooth 15.5-bit -> 9.5-bit with TPDF dither so cymbal & shaker tails never crackle or gate!
            const double bits = 15.5 - 6.0 * c;
            const double levels = std::exp2(bits);
            const double dither = nextTri() * (0.45 / levels);
            holdL = std::round((preLpL + dither) * levels) / levels;
            holdR = std::round((preLpR - dither) * levels) / levels;
        }
        // Warm analog DAC output reconstruction filter tracks sample-clock Nyquist smoothly + gentle makeup gain
        const double reconHz = std::clamp(targetClock * 0.50, 4000.0, safeFs * 0.43);
        const double makeup = 1.0 + 0.14 * c;
        const double filtL = reconL.tick(holdL, reconHz, 0.72, safeFs) * makeup;
        const double filtR = reconR.tick(holdR, reconHz, 0.72, safeFs) * makeup;

        const double wet = std::min(1.0, c * 1.05);
        ioL = ioL * (1.0 - wet) + filtL * wet;
        ioR = ioR * (1.0 - wet) + filtR * wet;
    }
};

} // namespace ss::dsp
