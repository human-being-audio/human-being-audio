// SPDX-License-Identifier: AGPL-3.0-or-later
// 24-Mode 2D Hammered Bronze Cymbal Plate with von Karman Modal Overlap Shimmer Wash,
// Audio-Rate Bending-Mode Cross-FM, Brass Sizzle Rivets & Continuous Foot-Clutch Physics.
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
        const double fc = std::clamp(fcHz, 120.0, fs * 0.44);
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
        return k * v1;
    }
};

struct CymbalPlate {
    // 24 coupled-form damped sinusoidal resonators (re, im)
    std::array<double, law::kPlateModeCount> re{};
    std::array<double, law::kPlateModeCount> im{};
    std::array<double, law::kPlateModeCount> ampPeak{};
    double shimmerLp = 0.0;
    double bloomFast = 0.0;
    double bloomSlow = 0.0;
    double washEnv = 0.0;
    double rivetEnv = 0.0;
    double rivetLp = 0.0;
    double rivetPrev = 0.0;
    double sloshEnv = 0.0;
    double lastStrikePos = 0.55;
    std::array<WashBand, 3> washL{};
    std::array<WashBand, 3> washR{};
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
        rivetEnv = 0.0;
        rivetLp = 0.0;
        rivetPrev = 0.0;
        sloshEnv = 0.0;
        lastStrikePos = 0.55;
        for (int i = 0; i < 3; ++i) {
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
        const double openWeight = 0.42 + 0.58 * open01;
        lastStrikePos = sp;

        // Bell hits excite clear resonant modes; bow/edge hits pour more energy into the Schroeder modal overlap wash!
        const double modalScale = (alloy == PlateAlloy::bellDome) ? 0.145 : (0.095 - 0.032 * sp);
        for (int i = 0; i < law::kPlateModeCount; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const double g = law::plateModeStrikeGain(alloy, i, sp);
            const double hiTilt = std::pow(0.86 + 0.16 * bright, static_cast<double>(i) * 0.24);
            const double ph = nextWhite() * 3.14159265;
            const double impulse = g * hiTilt * v * openWeight * modalScale;
            re[ui] += impulse * std::cos(ph);
            im[ui] += impulse * std::sin(ph);
        }
        // Excite the continuous high-frequency Schroeder overlap wash (strongest at bow/edge & open clutch!)
        const double edgeWash = (alloy == PlateAlloy::bellDome) ? (0.28 + 0.35 * sp) : (0.52 + 0.68 * sp);
        washEnv = std::min(1.5, washEnv * 0.35 + v * edgeWash * (0.45 + 0.65 * open01));
        bloomFast = std::min(1.4, bloomFast + v * (0.55 + 0.55 * sp));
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

        // Measure instantaneous low bending-mode wave & RMS to drive von Karman cross-FM & shimmer bloom!
        double lowEnergy = 0.0;
        double lowWave = 0.0;
        for (int i = 0; i < 6; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            lowEnergy += re[ui] * re[ui] + im[ui] * im[ui];
            lowWave += re[ui] * (1.0 - 0.12 * static_cast<double>(i));
        }
        const double lowRms = std::sqrt(lowEnergy + 1.0e-12);
        shimmerLp += (1.0 - std::exp(-invFs / 0.022)) * (lowRms - shimmerLp);

        // von Karman shimmer bloom: energy cascades from the stick strike into a swelling high-mode wash (15..45 ms!)
        const double bloomTau = (0.018 + 0.036 * open01) * choke;
        bloomFast *= std::exp(-invFs / std::max(0.004, effDecaySec * 0.65));
        bloomSlow += (1.0 - std::exp(-invFs / std::max(0.003, bloomTau))) * (bloomFast - bloomSlow);
        washEnv *= std::exp(-invFs / std::max(0.004, effDecaySec * (0.78 + 0.32 * shimmerAmt)));
        sloshEnv *= std::exp(-invFs / std::max(0.004, effDecaySec * 0.45));

        const double shimmerLevel = std::clamp(shimmerAmt, 0.0, 1.0);
        const double shimmerPump = shimmerLevel * (bloomSlow * 0.55 + shimmerLp * 1.35);
        const double sloshBuzz = law::clutchSloshFactor(open01) * (sloshEnv + shimmerLp * 1.4);
        const double hiNoiseL = nextWhite();
        const double hiNoiseR = nextWhite();

        // Subtle audio-rate bending FM spreads sterile pure modal sines into lush hammered bronze sidebands!
        const double modalFmDepth = (alloy == PlateAlloy::bellDome) ? (0.012 + 0.035 * shimmerLevel)
                                                                    : (0.045 + 0.16 * shimmerLevel + 0.10 * sloshBuzz);
        const double fmWave = std::tanh(lowWave * 4.5) * modalFmDepth;

        double sumL = 0.0;
        double sumR = 0.0;
        // Bell dome rings out clear modal partials; crash/ride/hi-hat alloys blend smoother bronze damping
        const double modalDampBase = (alloy == PlateAlloy::bellDome) ? 0.14 : 0.34;
        for (int i = 0; i < law::kPlateModeCount; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const double ratio = law::plateModeRatio(alloy, i, stretch);
            double fMode = basePitchHz * ratio;
            if (i >= 4)
                fMode *= (1.0 + fmWave * (0.28 + 0.045 * static_cast<double>(i)));
            if (fMode <= 35.0 || fMode >= nyqLimit) {
                re[ui] = 0.0;
                im[ui] = 0.0;
                ampPeak[ui] *= 0.9;
                continue;
            }
            const double modeFreqFactor = 1.0 + modalDampBase * static_cast<double>(i) * (1.0 - 0.30 * shimmerLevel);
            const double tau = std::max(0.003, effDecaySec / modeFreqFactor);
            const double r = std::exp(-invFs / tau);
            const double w = law::kTwoPi * fMode * invFs;
            const double c = std::cos(w) * r;
            const double s = std::sin(w) * r;

            // Inject broadband stick excitation + chaotic upper-mode shimmer scatter!
            double drive = exciterIn * 0.028 * law::kPlateAlloys[ai].gains[ui];
            if (i >= 6) {
                const double nPick = (i & 1) ? hiNoiseR : hiNoiseL;
                drive += (shimmerPump * 0.024 + sloshBuzz * 0.020) * nPick * law::kPlateAlloys[ai].gains[ui];
            }
            const double xOld = re[ui];
            const double yOld = im[ui];
            const double xNew = c * xOld - s * yOld + drive;
            const double yNew = s * xOld + c * yOld;
            const double magSq = xNew * xNew + yNew * yNew;
            const double sat = 1.0 / (1.0 + 0.35 * magSq);
            re[ui] = xNew * sat;
            im[ui] = yNew * sat;

            const double mag = std::sqrt(magSq);
            ampPeak[ui] = std::max(ampPeak[ui] * 0.996, mag);

            const int ang = law::kPlateAlloys[ai].angularOrder[ui];
            const double pan = ((ang & 1) ? 1.0 : -1.0) * (0.24 + 0.44 * (static_cast<double>(i) / 24.0)) * panSpread;
            sumL += re[ui] * (1.0 - pan);
            sumR += re[ui] * (1.0 + pan);
        }

        // Schroeder High-Frequency Modal Overlap Bronze Wash (3 alloy-tuned stereo formant bands: 2.6..15 kHz)
        // Gives hammered B20/B8/Titanium cymbals their unmistakable lush, glassy, continuous bronze shimmer!
        const double washEnergy =
            washEnv * (0.55 + 0.55 * shimmerLevel) + bloomSlow * (0.35 + 0.65 * shimmerLevel) + sloshBuzz * 0.42;
        double wOutL = 0.0;
        double wOutR = 0.0;
        if (washEnergy > 1.0e-5) {
            // Alloy spectral tinting (B20 warm glassy, B8 bright cutting, Titanium icy airy, Trash dark complex, Bell
            // focused)
            constexpr std::array<std::array<double, 3>, 5> kWashFreqs{{
                {3100.0, 6400.0, 11400.0}, // B20 Bronze
                {3800.0, 7800.0, 13400.0}, // B8 Sheet
                {4600.0, 9200.0, 15200.0}, // Titanium
                {2100.0, 4700.0, 9400.0},  // Trash Plate
                {2800.0, 5800.0, 10800.0}, // Bell Dome
            }};
            constexpr std::array<double, 3> kWashQ{1.15, 1.35, 1.10};
            constexpr std::array<double, 3> kWashGain{0.46, 0.72, 0.68};
            const double pitchMul = std::clamp(basePitchHz / 420.0, 0.65, 1.65);
            // Modulate broadband wash gently with modal signal so it fuses seamlessly with the discrete plate modes!
            const double modGateL = (0.72 + 0.28 * std::tanh(sumL * 2.5)) * hiNoiseL;
            const double modGateR = (0.72 + 0.28 * std::tanh(sumR * 2.5)) * hiNoiseR;
            const double srcL =
                (modGateL * (0.70 + 0.30 * panSpread) + modGateR * (0.30 * (1.0 - panSpread))) * washEnergy;
            const double srcR =
                (modGateR * (0.70 + 0.30 * panSpread) + modGateL * (0.30 * (1.0 - panSpread))) * washEnergy;
            for (int b = 0; b < 3; ++b) {
                const auto ub = static_cast<std::size_t>(b);
                const double fc = kWashFreqs[ai][ub] * pitchMul * (0.88 + 0.26 * lastStrikePos);
                const double q = kWashQ[ub] * (1.0 + 0.35 * (1.0 - shimmerLevel));
                wOutL += washL[ub].tickBp(srcL, fc, q, safeFs) * kWashGain[ub];
                wOutR += washR[ub].tickBp(srcR, fc * 1.018, q, safeFs) * kWashGain[ub];
            }
        }

        // Physical Brass Sizzle Rivet / Chain Contact Model:
        double rivetL = 0.0;
        double rivetR = 0.0;
        double sparkNow = 0.0;
        if (rivetsAmt > 0.005) {
            const double plateMotion = std::clamp(shimmerLp * 4.5 + washEnv * 0.85, 0.0, 1.0);
            const double bounceProb = rivetsAmt * plateMotion * (260.0 * invFs);
            const double u = 0.5 * (nextWhite() + 1.0);
            if (u < bounceProb) {
                rivetEnv = std::min(1.0, rivetEnv + 0.35 + 0.65 * plateMotion);
                sparkNow = rivetEnv;
            }
            rivetEnv *= std::exp(-invFs / 0.013);
            const double rIn = nextWhite() * rivetEnv * rivetsAmt * 0.42;
            const double hp = rIn - rivetPrev + 0.72 * rivetLp;
            rivetPrev = rIn;
            rivetLp = hp;
            const double rPan = nextWhite() * 0.45 * panSpread;
            rivetL = hp * (1.0 - rPan);
            rivetR = hp * (1.0 + rPan);
        } else {
            rivetEnv *= 0.95;
        }

        // Balance modal plate body vs shimmering Schroeder bronze wash (Bell leans modal; Crash/Ride/Hat lean lush
        // wash!)
        const double modalMix = (alloy == PlateAlloy::bellDome) ? 0.52 : (0.34 - 0.10 * lastStrikePos);
        const double washMix = (alloy == PlateAlloy::bellDome) ? 0.32 : (0.58 + 0.24 * lastStrikePos);
        return {
            (sumL * modalMix + wOutL * washMix + rivetL),
            (sumR * modalMix + wOutR * washMix + rivetR),
            std::clamp(std::max(shimmerLp * 3.8, bloomSlow * 0.9), 0.0, 1.0),
            std::clamp(std::max(sparkNow, rivetEnv), 0.0, 1.0),
        };
    }
};

} // namespace ss::dsp
