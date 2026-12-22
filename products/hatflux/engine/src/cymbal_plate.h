// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Physical Hand-Hammered Cast-Bronze Cymbal Plate Engine:
//   - 6 Stereo Chaotic Von Karman Cross-FM Inharmonic Bronze Oscillator Pairs (decaying modulation index
//     transitions naturally from explosive broadband metallic chaos -> liquid bronze shimmer -> warm golden ring)
//   - 16 Staggered Alloy-Voiced Bronze Resonator Bands with Frequency-Dependent Damping & Hand-Hammered Beating
//   - 3-Band Impact-Excited Stick-on-Bronze Resonator (authentic acoustic ride bow "ting" / cast bell crown,
//     excited strictly by Hertzian stick impact — zero pure-sine chime artifacts!)
//   - Half-Open Hi-Hat Rim-Grazing Chatter & 3-Mode Ringing Brass Sizzle Rivets
// Zero static white-noise wash; block-precomputed coefficients; 100% zero-allocation & [[clang::nonblocking]].
#pragma once

#include "ss/dsp_law.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ss::dsp {

// Fast, smooth, branch-minimal sine approximation on radians (max error < 1.2e-4, 100% [[clang::nonblocking]]).
inline double fastBronzeSin(double x) noexcept HBA_NONBLOCKING {
    constexpr double kInvTwoPi = 0.15915494309189533577;
    x -= std::floor(x * kInvTwoPi + 0.5) * law::kTwoPi;
    constexpr double kB = 4.0 / law::kPi;
    constexpr double kC = -4.0 / (law::kPi * law::kPi);
    const double y = kB * x + kC * x * std::abs(x);
    return 0.225 * (y * std::abs(y) - y) + y;
}

struct BronzeBandSvf {
    double s1 = 0.0;
    double s2 = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        s1 = 0.0;
        s2 = 0.0;
    }

    double tick(double x, double a1, double a2, double a3, double k) noexcept HBA_NONBLOCKING {
        const double v3 = x - s2;
        const double v1 = a1 * s1 + a2 * v3;
        const double v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return k * v1; // Exact 0 dB unity peak gain!
    }
};

struct CymbalPlate {
    static constexpr int kFmPairs = 6;
    static constexpr int kBands = 16;
    static constexpr int kPingBands = 3;
    static constexpr int kRivetModes = 3;

    // 6 stereo chaotic cross-FM bronze oscillator pairs (phase accumulators)
    std::array<double, kFmPairs> carPhL{};
    std::array<double, kFmPairs> carPhR{};
    std::array<double, kFmPairs> modPhL{};
    std::array<double, kFmPairs> modPhR{};

    // 16 staggered alloy-voiced bronze body resonator bands (L/R SVF + per-band frequency-dependent decay + beating!)
    std::array<BronzeBandSvf, kBands> bandL{};
    std::array<BronzeBandSvf, kBands> bandR{};
    std::array<double, kBands> bandEnv{};
    std::array<double, kBands> bandAtk{};
    std::array<double, kBands> beatPh{};

    // 3-band physical stick-on-bronze impact resonator (replaces synthetic sine pings with real struck metal!)
    std::array<BronzeBandSvf, kPingBands> pingL{};
    std::array<BronzeBandSvf, kPingBands> pingR{};
    double pingImpEnv = 0.0;
    double pingRingEnv = 0.0;

    // 3 ringing brass sizzle rivet chime modes (8.2..13.9 kHz)
    std::array<double, kRivetModes> rivRe{};
    std::array<double, kRivetModes> rivIm{};

    // Live 24-mode energy telemetry for 3D Chladni Cymbal Disc & Cymbal Deck visualizers
    std::array<double, law::kPlateModeCount> ampPeak{};

    // Smooth envelopes & states
    double betaEnv = 0.0;
    double betaAtk = 0.0;
    double microLpL = 0.0;
    double microLpR = 0.0;
    double shimmerLp = 0.0;
    double tankEnergy = 0.0;
    double strikeEnergy = 0.0;
    double sloshEnv = 0.0;
    double rimChatterEnv = 0.0;
    double rivetEnv = 0.0;
    double lastStrikePos = 0.55;
    double lastHardness = 0.60;
    double lastVelocity = 0.85;
    bool lastIsBrush = false;
    double plateHpL = 0.0;
    double plateHpR = 0.0;
    std::uint32_t rng = 0x7a3b91c5u;

    // Block-cached coefficients (updated once per block in prepareBlock for fast inner-loop speed!)
    struct BlockCache {
        double fs = 48000.0;
        double invFs = 1.0 / 48000.0;
        std::size_t ai = 0;
        double open01 = 0.5;
        double shimmerLevel = 0.5;
        double betaMul = 2.0;
        double betaAtkStep = 1.0;
        double betaDecMul = 0.9999;
        double strikeDecMul = 0.9999;
        double microLpG = 0.4;
        double hpG = 0.025;
        double pingImpDecMul = 0.98;
        double pingRingDecMul = 0.998;
        double pingLevel = 0.25;
        std::array<double, kFmPairs> carIncL{};
        std::array<double, kFmPairs> carIncR{};
        std::array<double, kFmPairs> modIncL{};
        std::array<double, kFmPairs> modIncR{};
        std::array<double, kBands> a1L{};
        std::array<double, kBands> a2L{};
        std::array<double, kBands> a3L{};
        std::array<double, kBands> kL{};
        std::array<double, kBands> a1R{};
        std::array<double, kBands> a2R{};
        std::array<double, kBands> a3R{};
        std::array<double, kBands> kR{};
        std::array<double, kBands> bandWeight{};
        std::array<double, kBands> bandDecMul{};
        std::array<double, kBands> bandAtkStep{};
        std::array<double, kBands> beatInc{};
        std::array<double, kBands> bandPan{};
        std::array<bool, kBands> bandActive{};
        std::array<double, kPingBands> pA1L{};
        std::array<double, kPingBands> pA2L{};
        std::array<double, kPingBands> pA3L{};
        std::array<double, kPingBands> pKL{};
        std::array<double, kPingBands> pA1R{};
        std::array<double, kPingBands> pA2R{};
        std::array<double, kPingBands> pA3R{};
        std::array<double, kPingBands> pKR{};
        std::array<double, kPingBands> pGain{};
        std::array<bool, kPingBands> pActive{};
        std::array<double, kRivetModes> rivCos{};
        std::array<double, kRivetModes> rivSin{};
    } bc{};

    void reset(std::uint32_t seed = 0x7a3b91c5u) noexcept HBA_NONBLOCKING {
        rng = seed ? seed : 0x7a3b91c5u;
        for (int i = 0; i < kFmPairs; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            carPhL[ui] = nextWhite() * law::kPi;
            carPhR[ui] = nextWhite() * law::kPi;
            modPhL[ui] = nextWhite() * law::kPi;
            modPhR[ui] = nextWhite() * law::kPi;
        }
        for (int b = 0; b < kBands; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            bandL[ub].reset();
            bandR[ub].reset();
            bandEnv[ub] = 0.0;
            bandAtk[ub] = 0.0;
            beatPh[ub] = nextWhite() * law::kPi;
        }
        for (int p = 0; p < kPingBands; ++p) {
            const auto up = static_cast<std::size_t>(p);
            pingL[up].reset();
            pingR[up].reset();
        }
        for (int m = 0; m < kRivetModes; ++m) {
            const auto um = static_cast<std::size_t>(m);
            rivRe[um] = 0.0;
            rivIm[um] = 0.0;
        }
        for (int i = 0; i < law::kPlateModeCount; ++i)
            ampPeak[static_cast<std::size_t>(i)] = 0.0;

        pingImpEnv = 0.0;
        pingRingEnv = 0.0;
        betaEnv = 0.0;
        betaAtk = 0.0;
        microLpL = 0.0;
        microLpR = 0.0;
        shimmerLp = 0.0;
        tankEnergy = 0.0;
        strikeEnergy = 0.0;
        sloshEnv = 0.0;
        rimChatterEnv = 0.0;
        rivetEnv = 0.0;
        lastStrikePos = 0.55;
        lastHardness = 0.60;
        lastVelocity = 0.85;
        lastIsBrush = false;
        plateHpL = 0.0;
        plateHpR = 0.0;
    }

    double nextWhite() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<double>(rng >> 8) * (1.0 / 8388608.0)) - 1.0;
    }

    // Strike the hand-hammered bronze plate at radial position strikePos (0=Bell, 0.45=Ride Bow, 1=Crash Edge).
    void strike(PlateAlloy alloy, double strikePos, double velocity, double hardness, double clutchOpen,
                bool isBrush = false) noexcept HBA_NONBLOCKING {
        const double v = std::clamp(velocity, 0.05, 1.0);
        const double sp = std::clamp(strikePos, 0.0, 1.0);
        const double hard = std::clamp(hardness, 0.0, 1.0);
        const double open01 = std::clamp(clutchOpen, 0.0, 1.0);
        lastStrikePos = sp;
        lastHardness = hard;
        lastVelocity = v;
        lastIsBrush = isBrush;

        // Randomize starting phases slightly on every strike so consecutive hits sound organically alive
        for (int i = 0; i < kFmPairs; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            carPhL[ui] = nextWhite() * law::kPi;
            carPhR[ui] = carPhL[ui] + 0.7 + 0.5 * nextWhite();
            modPhL[ui] = nextWhite() * law::kPi;
            modPhR[ui] = modPhL[ui] + 1.1 + 0.5 * nextWhite();
        }

        // Excite all 16 frequency-staggered bronze body resonator bands
        const double openWeight = 0.48 + 0.52 * open01;
        const double edgeWeight = (alloy == PlateAlloy::bellDome) ? (0.48 + 0.44 * sp) : (0.66 + 0.40 * sp);
        for (int b = 0; b < kBands; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double normB = static_cast<double>(b) / static_cast<double>(kBands - 1);
            const double strikeTilt = (alloy == PlateAlloy::bellDome)
                                          ? (1.12 - 0.42 * normB + 0.45 * sp * normB)
                                          : (0.60 + 0.54 * normB * (0.35 + 0.65 * sp) + 0.24 * hard * normB);
            const double target = std::min(1.35, v * openWeight * edgeWeight * strikeTilt);
            bandEnv[ub] = std::min(1.40, bandEnv[ub] * 0.28 + target);
            bandAtk[ub] = isBrush ? 0.02 : ((sp > 0.68 && open01 > 0.55) ? 0.14 : 0.70);
            beatPh[ub] = nextWhite() * law::kPi;
        }

        // Excite chaotic von Karman FM shimmer envelope
        betaEnv = std::min(1.30, betaEnv * 0.25 + v * (0.55 + 0.50 * sp) * (0.48 + 0.52 * open01));
        betaAtk = isBrush ? 0.04 : ((sp > 0.68 && open01 > 0.55) ? 0.18 : 0.80);

        // Excite physical stick-on-bronze impact resonator (silent on wire brushes!)
        if (!isBrush) {
            pingImpEnv = std::min(1.4, pingImpEnv * 0.2 + v * (0.45 + 0.55 * hard));
            pingRingEnv = std::min(1.2, pingRingEnv * 0.25 + v * (0.42 + 0.58 * open01));
        } else {
            pingImpEnv = 0.0;
            pingRingEnv = 0.0;
        }

        sloshEnv = std::max(sloshEnv, v * law::clutchSloshFactor(open01));
        tankEnergy = std::max(tankEnergy, v * 0.65);
        strikeEnergy = std::max(strikeEnergy, v * 1.3);
    }

    // Precompute all 16 bronze band SVF filters, chaotic FM increments, impact ping & rivet coefficients ONCE per
    // block!
    void prepareBlock(double fs, PlateAlloy alloy, double basePitchHz, double stretch, double decayMs,
                      double clutchOpen, double shimmerAmt, double chokeGain,
                      double panSpread) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);
        const double invFs = 1.0 / safeFs;
        const auto ai = static_cast<std::size_t>(std::clamp(static_cast<int>(alloy), 0, 4));
        const double open01 = std::clamp(clutchOpen, 0.0, 1.0);
        const double baseDecaySec = std::clamp(decayMs, 25.0, 5000.0) * 0.001 * law::clutchDecayScale(open01);
        const double choke = std::clamp(chokeGain, 0.012, 1.0);
        const double effDecaySec = std::max(0.004, baseDecaySec * choke);
        const double shimmerLevel = std::clamp(shimmerAmt, 0.0, 1.0);
        // Slow enough to leave short plates alone, whose chatter dies by itself.
        bc.strikeDecMul = std::exp(-invFs / std::max(0.8, 2.0 * effDecaySec));
        const double safePitch = std::clamp(basePitchHz, 120.0, 1600.0);
        const double nyqLimit = safeFs * 0.435;
        const double stretchPow = 1.0 + 0.30 * std::clamp(stretch, -0.35, 0.65);

        bc.fs = safeFs;
        bc.invFs = invFs;
        bc.ai = ai;
        bc.open01 = open01;
        bc.shimmerLevel = shimmerLevel;
        bc.microLpG = 1.0 - std::exp(-law::kTwoPi * 4400.0 * invFs);
        bc.hpG = 1.0 - std::exp(-law::kTwoPi * 225.0 * invFs);

        // Crash bloom rise time: fast snap on hats & ride bows, organic bloom on edge crashes & wire brushes!
        const double sp = lastStrikePos;
        const double bloomRiseSec =
            lastIsBrush ? 0.038 : ((open01 < 0.45) ? 0.0005 : (0.0012 + 0.0165 * (sp * sp) * (0.4 + 0.6 * open01)));
        bc.betaAtkStep = invFs / std::max(0.0004, bloomRiseSec * 1.15);
        bc.betaDecMul = std::exp(-invFs / std::max(0.006, effDecaySec * 0.28));
        bc.betaMul = (1.75 + 3.40 * shimmerLevel * (0.44 + 0.56 * sp)) * (0.56 + 0.44 * open01);

        // 1. Alloy-specific Chaotic Cross-FM Bronze Oscillator Clusters (6 stereo pairs = 12 carriers + 12 modulators)
        constexpr std::array<std::array<double, kFmPairs>, 5> kFmCarBase{{
            {612.0, 937.0, 1384.0, 1941.0, 2718.0, 3690.0},  // B20 Bronze (ref 380 Hz)
            {720.0, 1110.0, 1650.0, 2340.0, 3290.0, 4480.0}, // B8 Sheet (ref 440 Hz)
            {840.0, 1310.0, 1980.0, 2840.0, 3960.0, 5420.0}, // Titanium Dry (ref 480 Hz)
            {485.0, 742.0, 1090.0, 1525.0, 2140.0, 2980.0},  // Trash Plate China (ref 310 Hz)
            {920.0, 1480.0, 2190.0, 3120.0, 4340.0, 5880.0}, // Bell Dome (ref 560 Hz)
        }};
        constexpr std::array<std::array<double, kFmPairs>, 5> kFmModBase{{
            {863.0, 1421.0, 2117.0, 3049.0, 4283.0, 5811.0},
            {1030.0, 1690.0, 2510.0, 3620.0, 5110.0, 6940.0},
            {1210.0, 1990.0, 3040.0, 4410.0, 6180.0, 8450.0},
            {695.0, 1120.0, 1680.0, 2410.0, 3420.0, 4760.0},
            {1380.0, 2240.0, 3360.0, 4820.0, 6680.0, 8950.0},
        }};
        constexpr std::array<double, 5> kFmRefPitch{380.0, 440.0, 480.0, 310.0, 560.0};
        const double fmScale = std::clamp(safePitch / kFmRefPitch[ai], 0.45, 2.20);
        const double stretchTilt = 1.0 + 0.16 * std::clamp(stretch, -0.35, 0.65);

        for (int i = 0; i < kFmPairs; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const double fc = std::min(kFmCarBase[ai][ui] * fmScale * std::pow(stretchTilt, 0.22 * i), nyqLimit * 0.90);
            const double fm = std::min(kFmModBase[ai][ui] * fmScale * std::pow(stretchTilt, 0.25 * i), nyqLimit * 0.90);
            const double det = 1.0 + (0.0028 + 0.0011 * static_cast<double>(i)) * ((i & 1) ? -1.0 : 1.0);
            bc.carIncL[ui] = law::kTwoPi * fc * invFs;
            bc.carIncR[ui] = law::kTwoPi * std::min(fc * det, nyqLimit * 0.92) * invFs;
            bc.modIncL[ui] = law::kTwoPi * fm * invFs;
            bc.modIncR[ui] = law::kTwoPi * std::min(fm * det, nyqLimit * 0.92) * invFs;
        }

        // 2. 16 Staggered Alloy-Voiced Bronze Body Formant Resonators (musical bronze Q — never static, never pipey!)
        constexpr std::array<std::array<double, kBands>, 5> kBandRatios{{
            {1.82, 2.54, 3.31, 4.19, 5.12, 6.28, 7.64, 9.15, 10.88, 12.90, 15.25, 17.90, 21.10, 24.80, 29.20, 34.40},
            {2.15, 2.98, 3.92, 5.05, 6.32, 7.78, 9.45, 11.30, 13.40, 15.80, 18.55, 21.65, 25.20, 29.10, 33.60, 38.80},
            {2.35, 3.28, 4.42, 5.72, 7.22, 8.95, 10.90, 13.05, 15.50, 18.20, 21.25, 24.60, 28.35, 32.50, 37.10, 42.20},
            {1.45, 1.96, 2.52, 3.18, 3.95, 4.82, 5.84, 6.98, 8.35, 9.92, 11.75, 13.85, 16.30, 19.10, 22.40, 26.20},
            {1.98, 2.42, 2.98, 3.94, 4.79, 5.61, 6.48, 7.51, 8.62, 9.85, 11.18, 12.64, 14.22, 15.95, 17.80, 20.10},
        }};
        constexpr std::array<std::array<double, kBands>, 5> kBandQ{{
            {4.6, 5.0, 5.4, 5.8, 6.2, 6.4, 6.2, 5.9, 5.6, 5.2, 4.8, 4.4, 4.0, 3.6, 3.3, 3.0}, // B20 Bronze
            {4.4, 4.8, 5.2, 5.6, 5.8, 5.8, 5.5, 5.2, 4.9, 4.6, 4.2, 3.9, 3.6, 3.3, 3.1, 2.9}, // B8 Sheet
            {5.4, 5.8, 6.2, 6.4, 6.4, 6.2, 5.8, 5.4, 5.0, 4.6, 4.2, 3.9, 3.6, 3.3, 3.1, 2.9}, // Titanium Dry
            {5.0, 5.4, 5.8, 6.0, 6.2, 6.0, 5.8, 5.4, 5.0, 4.6, 4.3, 4.0, 3.7, 3.4, 3.2, 3.0}, // Trash China
            {9.5, 9.8, 9.4, 8.8, 8.0, 7.2, 6.6, 6.0, 5.5, 5.0, 4.6, 4.2, 3.9, 3.6, 3.3, 3.0}, // Bell Dome
        }};
        constexpr std::array<std::array<double, kBands>, 5> kBandW{{
            {0.18, 0.30, 0.44, 0.60, 0.80, 0.94, 1.00, 0.96, 0.92, 0.86, 0.80, 0.72, 0.62, 0.50, 0.38, 0.28},
            {0.14, 0.24, 0.38, 0.56, 0.76, 0.90, 1.00, 1.00, 0.96, 0.92, 0.86, 0.78, 0.68, 0.58, 0.46, 0.34},
            {0.12, 0.22, 0.38, 0.62, 0.86, 1.00, 0.96, 0.90, 0.82, 0.74, 0.66, 0.56, 0.46, 0.36, 0.28, 0.20},
            {0.38, 0.58, 0.80, 0.96, 1.00, 0.94, 0.88, 0.80, 0.74, 0.66, 0.58, 0.50, 0.42, 0.34, 0.26, 0.20},
            {0.82, 0.94, 1.00, 0.90, 0.80, 0.72, 0.64, 0.56, 0.48, 0.42, 0.36, 0.30, 0.25, 0.20, 0.16, 0.13},
        }};

        auto calcSvf = [&](double fc, double q, double& a1, double& a2, double& a3, double& k) {
            const double fSafe = std::clamp(fc, 120.0, nyqLimit);
            const double qSafe = std::clamp(q, 1.5, 28.0);
            const double g = std::tan(law::kPi * fSafe * invFs);
            k = 1.0 / qSafe;
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        };

        for (int b = 0; b < kBands; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double baseRatio = std::pow(kBandRatios[ai][ub], stretchPow);
            const double fc = safePitch * baseRatio * (0.92 + 0.16 * sp);
            if (fc >= nyqLimit) {
                bc.bandActive[ub] = false;
                continue;
            }
            bc.bandActive[ub] = true;
            const double q = kBandQ[ai][ub] * (1.06 - 0.14 * shimmerLevel);
            calcSvf(fc, q, bc.a1L[ub], bc.a2L[ub], bc.a3L[ub], bc.kL[ub]);
            calcSvf(std::min(fc * 1.009, nyqLimit), q, bc.a1R[ub], bc.a2R[ub], bc.a3R[ub], bc.kR[ub]);

            // Physical frequency-dependent cooling: 14 kHz decays ~3x faster than golden 2.5 kHz bronze!
            const double freqNorm = fc / 12000.0;
            const double freqDamp = 1.0 + 2.15 * std::pow(freqNorm, 1.35) * (1.16 - 0.36 * shimmerLevel);
            const double tauB = std::max(0.004, (effDecaySec * 0.50) / freqDamp);
            bc.bandDecMul[ub] = std::exp(-invFs / tauB);
            bc.bandAtkStep[ub] =
                invFs / std::max(0.00035, bloomRiseSec * (0.85 + 0.30 * (static_cast<double>(b) / 15.0)));

            const double beatHz = 1.65 + 0.46 * static_cast<double>(b);
            bc.beatInc[ub] = law::kTwoPi * beatHz * invFs;
            bc.bandWeight[ub] = kBandW[ai][ub];
            const double normB = static_cast<double>(b) / static_cast<double>(kBands - 1);
            bc.bandPan[ub] = ((b & 1) ? -1.0 : 1.0) * (0.14 + 0.24 * normB) * panSpread;
        }

        // 3. 3-Band Impact-Excited Stick-on-Bronze Resonator (authentic acoustic ping — zero sine-bell artifact!)
        //    - Bell Dome / Bell hit: singing cast-bronze dome crown excited purely by stick impact
        //    - Ride Bow: crisp, woody/glassy 25..45 ms "TAH / TING" articulation sitting cleanly over bronze wash
        //    - Edge Crash / Closed Hat: subtle bronze shoulder impact with zero chime ring!
        const bool isBell = (alloy == PlateAlloy::bellDome || sp < 0.22);
        const bool isBow = (!isBell && sp < 0.68 && open01 > 0.52);
        const double impMs = (lastHardness > 0.72) ? 0.0014 : 0.0024;
        bc.pingImpDecMul = std::exp(-invFs / impMs);
        bc.pingRingDecMul = std::exp(-invFs / std::max(0.008, (isBell ? 0.14 : (isBow ? 0.042 : 0.016)) * choke));

        if (lastIsBrush || open01 < 0.40) {
            bc.pingLevel = 0.0;
        } else if (alloy == PlateAlloy::bellDome) {
            bc.pingLevel = 0.78 * (1.0 - 0.45 * sp);
        } else if (isBell) {
            bc.pingLevel = 0.52;
        } else if (isBow) {
            bc.pingLevel = (alloy == PlateAlloy::titaniumDry ? 0.48 : 0.36) * std::clamp(1.05 - 0.65 * sp, 0.35, 1.0);
        } else {
            bc.pingLevel = 0.14;
        }

        constexpr std::array<double, kPingBands> kBellR{2.02, 3.38, 5.12};
        constexpr std::array<double, kPingBands> kBowR{6.15, 9.45, 13.80};
        constexpr std::array<double, kPingBands> kEdgeR{7.40, 11.80, 16.90};
        constexpr std::array<double, kPingBands> kBellQ{19.0, 17.5, 14.0};
        constexpr std::array<double, kPingBands> kBowQ{11.5, 10.5, 8.8};
        constexpr std::array<double, kPingBands> kEdgeQ{6.5, 5.8, 5.0};
        constexpr std::array<double, kPingBands> kPGain{0.75, 1.00, 0.68};

        for (int p = 0; p < kPingBands; ++p) {
            const auto up = static_cast<std::size_t>(p);
            const double ratio = isBell ? kBellR[up] : (isBow ? kBowR[up] : kEdgeR[up]);
            const double fP = safePitch * ratio * (0.94 + 0.12 * lastHardness);
            if (fP >= nyqLimit || bc.pingLevel <= 0.001) {
                bc.pActive[up] = false;
                continue;
            }
            bc.pActive[up] = true;
            const double baseQ = isBell ? kBellQ[up] : (isBow ? kBowQ[up] : kEdgeQ[up]);
            const double qP = (alloy == PlateAlloy::bellDome) ? baseQ * 1.15 : baseQ * (isBell ? 0.80 : 1.0);
            calcSvf(fP, qP, bc.pA1L[up], bc.pA2L[up], bc.pA3L[up], bc.pKL[up]);
            calcSvf(std::min(fP * 1.006, nyqLimit), qP, bc.pA1R[up], bc.pA2R[up], bc.pA3R[up], bc.pKR[up]);
            bc.pGain[up] = kPGain[up];
        }

        // 4. Musical Ringing Brass Sizzle Rivet Modes (8.2, 10.9, 13.8 kHz)
        constexpr std::array<double, kRivetModes> kRivetHz{8240.0, 10980.0, 13850.0};
        constexpr std::array<double, kRivetModes> kRivetTau{0.022, 0.017, 0.013};
        for (int m = 0; m < kRivetModes; ++m) {
            const auto um = static_cast<std::size_t>(m);
            const double fR = std::min(kRivetHz[um], nyqLimit);
            const double r = std::exp(-invFs / std::max(0.002, kRivetTau[um] * choke));
            const double w = law::kTwoPi * fR * invFs;
            bc.rivCos[um] = std::cos(w) * r;
            bc.rivSin[um] = std::sin(w) * r;
        }
    }

    struct Out {
        double l = 0.0;
        double r = 0.0;
        double shimmer = 0.0;
        double rivet = 0.0;
    };

    Out tick(double rivetsAmt, double chokeGain, double exciterIn, double panSpread) noexcept HBA_NONBLOCKING {
        const double invFs = bc.invFs;
        const double open01 = bc.open01;
        const double shimmerLevel = bc.shimmerLevel;
        const double choke = std::clamp(chokeGain, 0.012, 1.0);

        // Advance chaotic FM shimmer & half-open rim-chatter envelopes
        betaAtk = std::min(1.0, betaAtk + bc.betaAtkStep);
        betaEnv *= bc.betaDecMul;
        pingImpEnv *= bc.pingImpDecMul;
        pingRingEnv *= bc.pingRingDecMul;
        sloshEnv *= std::exp(-invFs / 0.14);

        // Chatter feeds the bands the tank follows, so what the strike put in bounds it, or it would sustain itself.
        strikeEnergy *= bc.strikeDecMul;
        const double sloshBuzz =
            law::clutchSloshFactor(open01) * (sloshEnv + std::min(tankEnergy, strikeEnergy) * 1.15);
        if (sloshBuzz > 0.018) {
            const double chatterProb = std::clamp(sloshBuzz * (260.0 * invFs), 0.0, 0.05);
            if (0.5 * (nextWhite() + 1.0) < chatterProb) {
                rimChatterEnv = std::min(1.0, rimChatterEnv + 0.24 + 0.42 * sloshBuzz);
                for (int b = 4; b < 13; ++b)
                    bandEnv[static_cast<std::size_t>(b)] =
                        std::min(1.15, bandEnv[static_cast<std::size_t>(b)] + 0.14 * sloshBuzz);
            }
        }
        rimChatterEnv *= std::exp(-invFs / 0.008);

        // Quick sleep check when completely decayed -> 0% idle CPU!
        double maxBandEnv = 0.0;
        for (int b = 0; b < kBands; ++b)
            maxBandEnv = std::max(maxBandEnv, bandEnv[static_cast<std::size_t>(b)]);

        if (maxBandEnv < 1.0e-5 && pingRingEnv < 1.0e-5 && rivetEnv < 1.0e-5 && std::abs(exciterIn) < 1.0e-5) {
            tankEnergy *= 0.90;
            shimmerLp *= 0.90;
            if (tankEnergy < 1.0e-6) {
                tankEnergy = 0.0;
                shimmerLp = 0.0;
            }
            return {0.0, 0.0, 0.0, 0.0};
        }

        // 1. Chaotic Cross-FM Bronze Oscillator Core (pure phase-correlated Bessel chaos, zero static!)
        const double wL = nextWhite();
        const double wR = nextWhite();
        microLpL += bc.microLpG * (wL - microLpL);
        microLpR += bc.microLpG * (wR - microLpR);

        const double idxNow = bc.betaMul * (0.64 + 0.36 * betaEnv * betaAtk + 0.32 * rimChatterEnv);
        double chaosL = exciterIn * 0.22;
        double chaosR = exciterIn * 0.22;
        for (int i = 0; i < kFmPairs; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            carPhL[ui] += bc.carIncL[ui];
            carPhR[ui] += bc.carIncR[ui];
            modPhL[ui] += bc.modIncL[ui];
            modPhR[ui] += bc.modIncR[ui];
            if (carPhL[ui] > law::kTwoPi)
                carPhL[ui] -= law::kTwoPi;
            if (carPhR[ui] > law::kTwoPi)
                carPhR[ui] -= law::kTwoPi;
            if (modPhL[ui] > law::kTwoPi)
                modPhL[ui] -= law::kTwoPi;
            if (modPhR[ui] > law::kTwoPi)
                modPhR[ui] -= law::kTwoPi;

            const double modL = fastBronzeSin(modPhL[ui] + 0.85 * idxNow * microLpL);
            const double modR = fastBronzeSin(modPhR[ui] + 0.85 * idxNow * microLpR);
            const double cL = fastBronzeSin(carPhL[ui] + idxNow * modL + 0.45 * idxNow * microLpL);
            const double cR = fastBronzeSin(carPhR[ui] + idxNow * modR + 0.45 * idxNow * microLpR);
            const double wPair = (0.55 + 0.45 * (static_cast<double>(i) / 5.0)) * (1.0 / 6.0);
            chaosL += cL * wPair;
            chaosR += cR * wPair;
        }

        // 2. Shape chaotic bronze through 16 staggered metallic body bands with frequency-dependent cooling & beating!
        double washL = 0.0;
        double washR = 0.0;
        double energySum = 0.0;
        const double beatDepth = 0.13 + 0.14 * shimmerLevel;

        for (int b = 0; b < kBands; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            bandAtk[ub] = std::min(1.0, bandAtk[ub] + bc.bandAtkStep[ub]);
            bandEnv[ub] *= bc.bandDecMul[ub];
            if (!bc.bandActive[ub] || bandEnv[ub] < 1.0e-5)
                continue;

            beatPh[ub] += bc.beatInc[ub];
            if (beatPh[ub] > law::kTwoPi)
                beatPh[ub] -= law::kTwoPi;
            const double beat = 1.0 + beatDepth * fastBronzeSin(beatPh[ub]);
            const double envNow = bandAtk[ub] * bandEnv[ub] * beat * bc.bandWeight[ub];

            const double bpL = bandL[ub].tick(chaosL, bc.a1L[ub], bc.a2L[ub], bc.a3L[ub], bc.kL[ub]) * envNow;
            const double bpR = bandR[ub].tick(chaosR, bc.a1R[ub], bc.a2R[ub], bc.a3R[ub], bc.kR[ub]) * envNow;
            const double pan = bc.bandPan[ub];
            washL += bpL * (1.0 - pan);
            washR += bpR * (1.0 + pan);
            energySum += envNow * envNow;

            const int mIdx = std::min(law::kPlateModeCount - 1, (b * 3) / 2);
            const auto um = static_cast<std::size_t>(mIdx);
            ampPeak[um] = std::max(ampPeak[um] * 0.994, std::min(1.0, (std::abs(bpL) + std::abs(bpR)) * 1.4));
            if (mIdx + 1 < law::kPlateModeCount)
                ampPeak[um + 1u] = std::max(ampPeak[um + 1u] * 0.994, ampPeak[um] * 0.85);
        }

        // 3. Impact-Excited 3-Band Stick-on-Bronze Resonator (authentic acoustic ride bow "ting" / cast bell!)
        double pOutL = 0.0;
        double pOutR = 0.0;
        if (bc.pingLevel > 0.001 && pingRingEnv > 1.0e-4) {
            const double pInL = exciterIn * 1.35 + (wL * 0.55 + chaosL * 0.85) * pingImpEnv * 1.45;
            const double pInR = exciterIn * 1.35 + (wR * 0.55 + chaosR * 0.85) * pingImpEnv * 1.45;
            for (int p = 0; p < kPingBands; ++p) {
                const auto up = static_cast<std::size_t>(p);
                if (!bc.pActive[up])
                    continue;
                // Scale up by sqrt(Q) gently so resonant strike rings naturally at balanced acoustic level
                const double boost = 1.65 * bc.pGain[up] * pingRingEnv;
                pOutL += pingL[up].tick(pInL, bc.pA1L[up], bc.pA2L[up], bc.pA3L[up], bc.pKL[up]) * boost;
                pOutR += pingR[up].tick(pInR, bc.pA1R[up], bc.pA2R[up], bc.pA3R[up], bc.pKR[up]) * boost;
            }
        }

        // 4. Musical 3-Mode Ringing Brass Sizzle Rivets (delicate jazz brass dance, zero static pops!)
        double rivetL = 0.0;
        double rivetR = 0.0;
        double sparkNow = 0.0;
        if (rivetsAmt > 0.005) {
            const double plateMotion = std::clamp(tankEnergy * 1.35, 0.0, 1.0);
            const double bounceProb = rivetsAmt * plateMotion * (155.0 * invFs);
            if (0.5 * (nextWhite() + 1.0) < bounceProb) {
                const double kick = (0.14 + 0.34 * plateMotion) * rivetsAmt;
                rivetEnv = std::min(1.0, rivetEnv + 0.30 + 0.44 * plateMotion);
                sparkNow = rivetEnv;
                for (int m = 0; m < kRivetModes; ++m) {
                    const auto um = static_cast<std::size_t>(m);
                    const double ph = nextWhite() * law::kPi;
                    const double kw = (m == 0 ? 0.32 : (m == 1 ? 0.26 : 0.20));
                    rivRe[um] += kick * kw * std::cos(ph);
                    rivIm[um] += kick * kw * std::sin(ph);
                }
            }
            rivetEnv *= std::exp(-invFs / 0.015);
            for (int m = 0; m < kRivetModes; ++m) {
                const auto um = static_cast<std::size_t>(m);
                const double nRe = bc.rivCos[um] * rivRe[um] - bc.rivSin[um] * rivIm[um];
                const double nIm = bc.rivSin[um] * rivRe[um] + bc.rivCos[um] * rivIm[um];
                rivRe[um] = nRe;
                rivIm[um] = nIm;
                const double pan = (m == 0 ? -0.35 : (m == 1 ? 0.38 : 0.05)) * panSpread;
                rivetL += nRe * (1.0 - pan);
                rivetR += nRe * (1.0 + pan);
            }
        } else {
            rivetEnv *= 0.94;
        }

        // Blend liquid bronze body + acoustic stick-on-bronze impact ping + brass sizzle rivets!
        double outL = (washL * 0.44 + pOutL * bc.pingLevel + rivetL * 0.45) * choke;
        double outR = (washR * 0.44 + pOutR * bc.pingLevel + rivetR * 0.45) * choke;

        // Clean 225 Hz overhead plate body HPF
        plateHpL += bc.hpG * (outL - plateHpL);
        plateHpR += bc.hpG * (outR - plateHpR);
        outL -= plateHpL;
        outR -= plateHpR;

        const double instE = std::sqrt(energySum * (1.0 / 16.0) + 1.0e-16) * choke;
        tankEnergy += (1.0 - std::exp(-invFs / 0.016)) * (instE - tankEnergy);
        shimmerLp += (1.0 - std::exp(-invFs / 0.022)) * (instE - shimmerLp);

        return {
            outL,
            outR,
            std::clamp(shimmerLp * 1.45, 0.0, 1.0),
            std::clamp(std::max(sparkNow, rivetEnv), 0.0, 1.0),
        };
    }
};

} // namespace ss::dsp
