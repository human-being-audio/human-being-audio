// SPDX-License-Identifier: AGPL-3.0-or-later
// 24-Mode 2D Hammered Bronze Cymbal Plate with 4-Stage Prime Flexural Wave Dispersion,
// 5-Band Alloy-Voiced Schroeder Modal-Overlap Wash, Half-Open Rim Chatter & Brass Sizzle Rivets.
#pragma once

#include "ss/dsp_law.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ss::dsp {

struct WashBand {
    double s1 = 0.0;
    double s2 = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        s1 = 0.0;
        s2 = 0.0;
    }

    double tickBp(double x, double fcHz, double q, double fs) noexcept HBA_NONBLOCKING {
        const double fc = std::clamp(fcHz, 160.0, fs * 0.44);
        const double qSafe = std::clamp(q, 0.55, 8.0);
        const double g = std::tan(law::kPi * fc / fs);
        const double k = 1.0 / qSafe;
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        const double v3 = x - s2;
        const double v1 = a1 * s1 + a2 * v3;
        const double v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return k * v1; // Exact 0 dB unity peak gain!
    }
};

// Short prime-delay Schroeder allpass modelling physical flexural wave dispersion across a thin bronze plate.
struct FlexuralAllpass {
    static constexpr int kMaxLen = 128;
    std::array<double, kMaxLen> buf{};
    int idx = 0;

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kMaxLen; ++i)
            buf[static_cast<std::size_t>(i)] = 0.0;
        idx = 0;
    }

    double tick(double x, int delaySamples, double g) noexcept HBA_NONBLOCKING {
        const int len = std::clamp(delaySamples, 3, kMaxLen - 1);
        const int p = idx % len;
        const double z = buf[static_cast<std::size_t>(p)];
        const double w = x + g * z;
        buf[static_cast<std::size_t>(p)] = w;
        idx = (p + 1) % len;
        return z - g * w;
    }
};

struct CymbalPlate {
    static constexpr int kWashBands = 5;
    static constexpr int kDispStages = 4;

    // 24 coupled-form damped sinusoidal resonators (re, im)
    std::array<double, law::kPlateModeCount> re{};
    std::array<double, law::kPlateModeCount> im{};
    std::array<double, law::kPlateModeCount> ampPeak{};

    double shimmerLp = 0.0;
    double bloomFast = 0.0;
    double bloomSlow = 0.0;
    double washEnv = 0.0;
    double rimChatterEnv = 0.0;
    double sloshEnv = 0.0;
    double rivetEnv = 0.0;
    double rivetLp = 0.0;
    double rivetPrev = 0.0;
    double lastStrikePos = 0.55;
    double plateHpL = 0.0;
    double plateHpR = 0.0;

    std::array<FlexuralAllpass, kDispStages> dispL{};
    std::array<FlexuralAllpass, kDispStages> dispR{};
    std::array<WashBand, kWashBands> washL{};
    std::array<WashBand, kWashBands> washR{};
    std::uint32_t rng = 0x7a3b91c5u;

    void reset(std::uint32_t seed = 0x7a3b91c5u) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < law::kPlateModeCount; ++i) {
            re[static_cast<std::size_t>(i)] = 0.0;
            im[static_cast<std::size_t>(i)] = 0.0;
            ampPeak[static_cast<std::size_t>(i)] = 0.0;
        }
        shimmerLp = 0.0;
        bloomFast = 0.0;
        bloomSlow = 0.0;
        washEnv = 0.0;
        rimChatterEnv = 0.0;
        sloshEnv = 0.0;
        rivetEnv = 0.0;
        rivetLp = 0.0;
        rivetPrev = 0.0;
        lastStrikePos = 0.55;
        plateHpL = 0.0;
        plateHpR = 0.0;
        for (int i = 0; i < kDispStages; ++i) {
            dispL[static_cast<std::size_t>(i)].reset();
            dispR[static_cast<std::size_t>(i)].reset();
        }
        for (int i = 0; i < kWashBands; ++i) {
            washL[static_cast<std::size_t>(i)].reset();
            washR[static_cast<std::size_t>(i)].reset();
        }
        rng = seed ? seed : 0x7a3b91c5u;
    }

    double nextWhite() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<double>(rng >> 8) * (1.0 / 8388608.0)) - 1.0;
    }

    // Strike the 24-mode plate at radial position strikePos (0=Bell, 1=Edge) with velocity & brightness!
    void strike(PlateAlloy alloy, double strikePos, double velocity, double hardness,
                double clutchOpen) noexcept HBA_NONBLOCKING {
        const double v = std::clamp(velocity, 0.05, 1.0);
        const double sp = std::clamp(strikePos, 0.0, 1.0);
        const double bright = 0.45 + 0.55 * std::clamp(hardness, 0.0, 1.0);
        const double open01 = std::clamp(clutchOpen, 0.0, 1.0);
        const double openWeight = 0.38 + 0.62 * open01;
        lastStrikePos = sp;

        // Bell hits excite clear resonant cast-bell partials; bow & edge hits balance subtle bronze body with lush wash
        const double modalScale = (alloy == PlateAlloy::bellDome) ? 0.115 : (0.068 - 0.022 * sp);
        for (int i = 0; i < law::kPlateModeCount; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const double g = law::plateModeStrikeGain(alloy, i, sp);
            // Attenuate muddy low-mid modes on bow/edge & closed-clutch hits so acoustic hats/rides stay glassy & clean
            double lowTrim = 1.0;
            if (alloy != PlateAlloy::bellDome && i < 8) {
                const double t = static_cast<double>(i) / 8.0;
                const double bellFocus = (1.0 - sp) * 0.58 + open01 * 0.24;
                lowTrim = std::clamp(0.18 + 0.82 * t + bellFocus * (1.0 - t) * 0.62, 0.16, 1.0);
            }
            const double hiTilt = std::pow(0.88 + 0.14 * bright, static_cast<double>(i) * 0.22);
            const double ph = nextWhite() * 3.14159265;
            const double impulse = g * lowTrim * hiTilt * v * openWeight * modalScale;
            re[ui] += impulse * std::cos(ph);
            im[ui] += impulse * std::sin(ph);
        }

        // Excite the continuous high-frequency Schroeder modal-overlap shimmer (stronger on bow/edge & open clutch)
        const double edgeWash = (alloy == PlateAlloy::bellDome) ? (0.24 + 0.34 * sp) : (0.50 + 0.58 * sp);
        washEnv = std::min(1.25, washEnv * 0.32 + v * edgeWash * (0.42 + 0.64 * open01));
        bloomFast = std::min(1.15, bloomFast * 0.30 + v * (0.45 + 0.55 * sp));
        sloshEnv = std::max(sloshEnv, v * law::clutchSloshFactor(open01));
    }

    struct Out {
        double l = 0.0;
        double r = 0.0;
        double shimmer = 0.0;
        double rivet = 0.0;
    };

    Out tick(double fs, PlateAlloy alloy, double basePitchHz, double stretch, double decayMs, double clutchOpen,
             double shimmerAmt, double rivetsAmt, double chokeGain, double exciterIn,
             double panSpread) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);
        const double invFs = 1.0 / safeFs;
        const auto ai = static_cast<std::size_t>(std::clamp(static_cast<int>(alloy), 0, 4));
        const double open01 = std::clamp(clutchOpen, 0.0, 1.0);
        const double baseDecaySec = std::clamp(decayMs, 25.0, 5000.0) * 0.001 * law::clutchDecayScale(open01);
        const double choke = std::clamp(chokeGain, 0.015, 1.0);
        const double effDecaySec = std::max(0.0035, baseDecaySec * choke);
        const double nyqLimit = safeFs * 0.44;
        const double shimmerLevel = std::clamp(shimmerAmt, 0.0, 1.0);

        // Measure smooth low-mode plate energy to drive realistic von Karman tension stiffening & shimmer bloom
        double lowEnergy = 0.0;
        for (int i = 0; i < 6; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            lowEnergy += re[ui] * re[ui] + im[ui] * im[ui];
        }
        const double lowRms = std::sqrt(lowEnergy + 1.0e-12);
        shimmerLp += (1.0 - std::exp(-invFs / 0.024)) * (lowRms - shimmerLp);

        // von Karman shimmer cascade: stick strike swells smoothly into high-frequency bronze shimmer over 16..38 ms
        const double bloomTau = (0.016 + 0.032 * open01) * choke;
        bloomFast *= std::exp(-invFs / std::max(0.004, effDecaySec * 0.62));
        bloomSlow += (1.0 - std::exp(-invFs / std::max(0.003, bloomTau))) * (bloomFast - bloomSlow);
        washEnv *= std::exp(-invFs / std::max(0.004, effDecaySec * (0.76 + 0.34 * shimmerLevel)));
        sloshEnv *= std::exp(-invFs / std::max(0.004, effDecaySec * 0.48));

        // Subtle physical tension stiffening from plate displacement (no harsh audio-rate FM rasp!)
        const double pitchShift = 1.0 + std::min(0.018, shimmerLp * (0.012 + 0.032 * shimmerLevel));
        const double hiNoiseL = nextWhite();
        const double hiNoiseR = nextWhite();
        const double sloshBuzz = law::clutchSloshFactor(open01) * (sloshEnv + shimmerLp * 1.1);

        // Physical half-open hi-hat rim chatter: intermittent gentle grazing impulses between top & bottom rims!
        if (sloshBuzz > 0.015) {
            const double chatterProb = std::clamp(sloshBuzz * (310.0 * invFs), 0.0, 0.06);
            if (0.5 * (nextWhite() + 1.0) < chatterProb) {
                rimChatterEnv = std::min(1.0, rimChatterEnv + 0.28 + 0.48 * sloshBuzz);
            }
        }
        rimChatterEnv *= std::exp(-invFs / 0.0085);

        double sumL = 0.0;
        double sumR = 0.0;
        const double modalDampBase = (alloy == PlateAlloy::bellDome) ? 0.12 : 0.24;
        for (int i = 0; i < law::kPlateModeCount; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const double ratio = law::plateModeRatio(alloy, i, stretch);
            double fMode = basePitchHz * ratio * pitchShift;
            if (fMode <= 45.0 || fMode >= nyqLimit) {
                re[ui] = 0.0;
                im[ui] = 0.0;
                ampPeak[ui] *= 0.9;
                continue;
            }
            const double modeFreqFactor = 1.0 + modalDampBase * static_cast<double>(i) * (1.0 - 0.34 * shimmerLevel);
            const double tau = std::max(0.003, effDecaySec / modeFreqFactor);
            const double r = std::exp(-invFs / tau);
            const double w = law::kTwoPi * fMode * invFs;
            const double c = std::cos(w) * r;
            const double s = std::sin(w) * r;

            // Inject clean Hertzian stick impulse + gentle upper-mode shimmer scatter
            double drive = exciterIn * 0.022 * law::kPlateAlloys[ai].gains[ui];
            if (i >= 8) {
                const double nPick = (i & 1) ? hiNoiseR : hiNoiseL;
                drive += (bloomSlow * shimmerLevel * 0.008 + rimChatterEnv * 0.009) * nPick *
                         law::kPlateAlloys[ai].gains[ui];
            }
            const double xOld = re[ui];
            const double yOld = im[ui];
            const double xNew = c * xOld - s * yOld + drive;
            const double yNew = s * xOld + c * yOld;
            const double magSq = xNew * xNew + yNew * yNew;
            const double sat = 1.0 / (1.0 + 0.22 * magSq);
            re[ui] = xNew * sat;
            im[ui] = yNew * sat;

            const double mag = std::sqrt(magSq);
            ampPeak[ui] = std::max(ampPeak[ui] * 0.996, mag);

            const int ang = law::kPlateAlloys[ai].angularOrder[ui];
            const double pan = ((ang & 1) ? 1.0 : -1.0) * (0.20 + 0.42 * (static_cast<double>(i) / 24.0)) * panSpread;
            sumL += re[ui] * (1.0 - pan);
            sumR += re[ui] * (1.0 + pan);
        }

        // 4-Stage Prime Flexural Wave Dispersion Cascade: turns discrete modes into glassy, liquid hammered bronze!
        const double srScale = safeFs / 48000.0;
        constexpr std::array<int, kDispStages> kPrimeL{17, 29, 43, 67};
        constexpr std::array<int, kDispStages> kPrimeR{19, 31, 47, 73};
        const double dispG =
            (alloy == PlateAlloy::bellDome) ? (0.34 + 0.18 * shimmerLevel) : (0.48 + 0.26 * shimmerLevel);
        double modalL = sumL;
        double modalR = sumR;
        for (int st = 0; st < kDispStages; ++st) {
            const auto ust = static_cast<std::size_t>(st);
            const int dL = static_cast<int>(std::lround(static_cast<double>(kPrimeL[ust]) * srScale));
            const int dR = static_cast<int>(std::lround(static_cast<double>(kPrimeR[ust]) * srScale));
            modalL = dispL[ust].tick(modalL, dL, dispG);
            modalR = dispR[ust].tick(modalR, dR, dispG);
        }
        // Blend direct bell clarity with dispersed liquid bronze plate wave
        const double dispBlend = (alloy == PlateAlloy::bellDome) ? 0.38 : (0.58 + 0.24 * lastStrikePos);
        const double bodyL = sumL * (1.0 - dispBlend) + modalL * dispBlend;
        const double bodyR = sumR * (1.0 - dispBlend) + modalR * dispBlend;

        // 5-Band Alloy-Voiced Schroeder Modal-Overlap High-Frequency Bronze Wash (2.6..15.4 kHz, clean & silky!)
        const double washEnergy =
            washEnv * (0.42 + 0.48 * shimmerLevel) + bloomSlow * (0.26 + 0.56 * shimmerLevel) + rimChatterEnv * 0.34;
        double wOutL = 0.0;
        double wOutR = 0.0;
        if (washEnergy > 1.0e-5) {
            constexpr std::array<std::array<double, kWashBands>, 5> kWashFreqs{{
                {2650.0, 4650.0, 7400.0, 10800.0, 14600.0},  // B20 Bronze: rich warm dark-glassy Turkish shimmer
                {3200.0, 5600.0, 8600.0, 12200.0, 15600.0},  // B8 Sheet: crisp bright studio brilliance
                {3800.0, 6800.0, 10200.0, 13600.0, 16200.0}, // Titanium: tight airy precision sparkle
                {1950.0, 3650.0, 6100.0, 9200.0, 13000.0},   // Trash Plate: dark complex china wash
                {2400.0, 4300.0, 6900.0, 10200.0, 13800.0},  // Bell Dome: focused warm overhead tail
            }};
            constexpr std::array<double, kWashBands> kWashQ{1.45, 1.55, 1.40, 1.25, 1.10};
            constexpr std::array<double, kWashBands> kWashGain{0.34, 0.54, 0.66, 0.60, 0.44};
            const double pitchMul = std::clamp(basePitchHz / 420.0, 0.68, 1.55);
            const double srcL =
                (hiNoiseL * (0.76 + 0.24 * panSpread) + hiNoiseR * (0.24 * (1.0 - panSpread))) * washEnergy;
            const double srcR =
                (hiNoiseR * (0.76 + 0.24 * panSpread) + hiNoiseL * (0.24 * (1.0 - panSpread))) * washEnergy;
            for (int b = 0; b < kWashBands; ++b) {
                const auto ub = static_cast<std::size_t>(b);
                const double fc = kWashFreqs[ai][ub] * pitchMul * (0.90 + 0.20 * lastStrikePos);
                const double q = kWashQ[ub] * (1.0 + 0.28 * (1.0 - shimmerLevel));
                wOutL += washL[ub].tickBp(srcL, fc, q, safeFs) * kWashGain[ub];
                wOutR += washR[ub].tickBp(srcR, fc * 1.015, q, safeFs) * kWashGain[ub];
            }
        }

        // Delicate Physical Brass Sizzle Rivet / Chain Contact Sparkles (7.5..14 kHz)
        double rivetL = 0.0;
        double rivetR = 0.0;
        double sparkNow = 0.0;
        if (rivetsAmt > 0.005) {
            const double plateMotion = std::clamp(shimmerLp * 4.2 + washEnv * 0.75, 0.0, 1.0);
            const double bounceProb = rivetsAmt * plateMotion * (210.0 * invFs);
            if (0.5 * (nextWhite() + 1.0) < bounceProb) {
                rivetEnv = std::min(1.0, rivetEnv + 0.30 + 0.55 * plateMotion);
                sparkNow = rivetEnv;
            }
            rivetEnv *= std::exp(-invFs / 0.011);
            const double rIn = nextWhite() * rivetEnv * rivetsAmt * 0.30;
            const double hp = rIn - rivetPrev + 0.78 * rivetLp;
            rivetPrev = rIn;
            rivetLp = hp;
            const double rPan = nextWhite() * 0.42 * panSpread;
            rivetL = hp * (1.0 - rPan);
            rivetR = hp * (1.0 + rPan);
        } else {
            rivetEnv *= 0.95;
        }

        // Clean acoustic balance: cast bell clarity on bell strikes, liquid bronze shimmer on bow/edge hits!
        const double modalMix = (alloy == PlateAlloy::bellDome) ? 0.58 : (0.40 - 0.10 * lastStrikePos);
        const double washMix = (alloy == PlateAlloy::bellDome) ? 0.26 : (0.48 + 0.22 * lastStrikePos);
        double outL = bodyL * modalMix + wOutL * washMix + rivetL;
        double outR = bodyR * modalMix + wOutR * washMix + rivetR;

        // Gentle 160 Hz acoustic plate body cleanup HPF so cymbals never rumble in the sub band
        const double hpG = 1.0 - std::exp(-law::kTwoPi * 160.0 * invFs);
        plateHpL += hpG * (outL - plateHpL);
        plateHpR += hpG * (outR - plateHpR);
        outL -= plateHpL;
        outR -= plateHpR;

        return {
            outL,
            outR,
            std::clamp(std::max(shimmerLp * 3.8, bloomSlow * 0.9), 0.0, 1.0),
            std::clamp(std::max(sparkNow, rivetEnv), 0.0, 1.0),
        };
    }
};

} // namespace ss::dsp
