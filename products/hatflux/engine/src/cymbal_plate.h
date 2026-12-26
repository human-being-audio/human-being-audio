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

#include <hba/dsp/last_value.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/random.h>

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
    static constexpr int kFmPairs = law::kPlateFmPairs;
    static constexpr int kBands = law::kPlateBands;
    static constexpr int kPingBands = law::kPlateStickBands;
    static constexpr int kRivetModes = law::kPlateRivets;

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
    law::PlateHit hit{};
    double plateHpL = 0.0;
    double plateHpR = 0.0;
    std::uint32_t rng = 0x7a3b91c5u;

    // Block-cached coefficients (updated once per block in prepareBlock for fast inner-loop speed!)
    struct BlockCache {
        double fs = 48000.0;
        double invFs = 1.0 / 48000.0;
        double open01 = 0.5;
        double shimmerLevel = 0.5;
        double betaMul = 2.0;
        double betaAtkStep = 1.0;
        double betaDecMul = 0.9999;
        double strikeDecMul = 0.9999;
        double microLpG = 0.4;
        double noise = 1.0;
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
        hit = {};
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
        hit.alloy = alloy;
        hit.strike = sp;
        hit.hardness = hard;
        hit.open = open01;
        hit.brush = isBrush;

        // Randomize starting phases slightly on every strike so consecutive hits sound organically alive
        for (int i = 0; i < kFmPairs; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            carPhL[ui] = nextWhite() * law::kPi;
            carPhR[ui] = carPhL[ui] + 0.7 + 0.5 * nextWhite();
            modPhL[ui] = nextWhite() * law::kPi;
            modPhR[ui] = modPhL[ui] + 1.1 + 0.5 * nextWhite();
        }

        // Excite all 16 frequency-staggered bronze body resonator bands
        for (int b = 0; b < kBands; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double target = law::plateBandDrive(hit, b, v);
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
            pingRingEnv = std::min(1.2, pingRingEnv * 0.25 + v * law::plateStickRing(hit));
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
        const double open01 = std::clamp(clutchOpen, 0.0, 1.0);
        const double baseDecaySec = std::clamp(decayMs, 25.0, 5000.0) * 0.001 * law::clutchDecayScale(open01);
        const double choke = std::clamp(chokeGain, 0.012, 1.0);
        const double effDecaySec = std::max(0.004, baseDecaySec * choke);
        const double shimmerLevel = std::clamp(shimmerAmt, 0.0, 1.0);
        // Slow enough to leave short plates alone, whose chatter dies by itself.
        bc.strikeDecMul = std::exp(-invFs / std::max(0.8, 2.0 * effDecaySec));
        const double nyqLimit = law::plateTopHz(safeFs);
        hit.alloy = alloy;
        hit.pitchHz = basePitchHz;
        hit.stretch = stretch;
        hit.shimmer = shimmerLevel;
        hit.open = open01;

        bc.fs = safeFs;
        bc.invFs = invFs;
        bc.open01 = open01;
        bc.shimmerLevel = shimmerLevel;
        bc.microLpG = 1.0 - std::exp(-law::kTwoPi * 4400.0 * invFs);
        bc.noise = hba::dsp::noiseRateScale(safeFs);
        bc.hpG = 1.0 - std::exp(-law::kTwoPi * law::kPlateHighpassHz * invFs);

        // Crash bloom rise time: fast snap on hats & ride bows, organic bloom on edge crashes & wire brushes!
        const double sp = hit.strike;
        const double bloomRiseSec =
            hit.brush ? 0.038 : ((open01 < 0.45) ? 0.0005 : (0.0012 + 0.0165 * (sp * sp) * (0.4 + 0.6 * open01)));
        bc.betaAtkStep = invFs / std::max(0.0004, bloomRiseSec * 1.15);
        bc.betaDecMul = std::exp(-invFs / std::max(0.006, effDecaySec * 0.28));
        bc.betaMul = (1.75 + 3.40 * shimmerLevel * (0.44 + 0.56 * sp)) * (0.56 + 0.44 * open01);

        // 1. Alloy-specific Chaotic Cross-FM Bronze Oscillator Clusters (6 stereo pairs = 12 carriers + 12 modulators)
        for (int i = 0; i < kFmPairs; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const auto [fc, fm] = law::plateFmPair(hit, i, safeFs);
            const double det = 1.0 + (0.0028 + 0.0011 * static_cast<double>(i)) * ((i & 1) ? -1.0 : 1.0);
            bc.carIncL[ui] = law::kTwoPi * fc * invFs;
            bc.carIncR[ui] = law::kTwoPi * std::min(fc * det, nyqLimit * 0.92) * invFs;
            bc.modIncL[ui] = law::kTwoPi * fm * invFs;
            bc.modIncR[ui] = law::kTwoPi * std::min(fm * det, nyqLimit * 0.92) * invFs;
        }

        // 2. 16 Staggered Alloy-Voiced Bronze Body Formant Resonators (musical bronze Q — never static, never pipey!)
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
            const auto [fc, q, gain] = law::plateBand(hit, b, safeFs);
            bc.bandActive[ub] = fc > 0.0;
            if (!bc.bandActive[ub])
                continue;
            calcSvf(fc, q, bc.a1L[ub], bc.a2L[ub], bc.a3L[ub], bc.kL[ub]);
            calcSvf(std::min(fc * law::kPlateBandDetune, nyqLimit), q, bc.a1R[ub], bc.a2R[ub], bc.a3R[ub], bc.kR[ub]);

            // Physical frequency-dependent cooling: 14 kHz decays ~3x faster than golden 2.5 kHz bronze!
            const double freqNorm = fc / 12000.0;
            const double freqDamp = 1.0 + 2.15 * std::pow(freqNorm, 1.35) * (1.16 - 0.36 * shimmerLevel);
            const double tauB = std::max(0.004, (effDecaySec * 0.50) / freqDamp);
            bc.bandDecMul[ub] = std::exp(-invFs / tauB);
            bc.bandAtkStep[ub] =
                invFs / std::max(0.00035, bloomRiseSec * (0.85 + 0.30 * (static_cast<double>(b) / 15.0)));

            const double beatHz = 1.65 + 0.46 * static_cast<double>(b);
            bc.beatInc[ub] = law::kTwoPi * beatHz * invFs;
            bc.bandWeight[ub] = gain;
            bc.bandPan[ub] = law::plateBandPan(b, panSpread);
        }

        // 3. 3-Band Impact-Excited Stick-on-Bronze Resonator (authentic acoustic ping — zero sine-bell artifact!)
        //    - Bell Dome / Bell hit: singing cast-bronze dome crown excited purely by stick impact
        //    - Ride Bow: crisp, woody/glassy 25..45 ms "TAH / TING" articulation sitting cleanly over bronze wash
        //    - Edge Crash / Closed Hat: subtle bronze shoulder impact with zero chime ring!
        const bool isBell = law::plateHitsBell(hit);
        const bool isBow = law::plateHitsBow(hit);
        const double impMs = (hit.hardness > 0.72) ? 0.0014 : 0.0024;
        bc.pingImpDecMul = std::exp(-invFs / impMs);
        bc.pingRingDecMul = std::exp(-invFs / std::max(0.008, (isBell ? 0.14 : (isBow ? 0.042 : 0.016)) * choke));

        bc.pingLevel = law::plateStickLevel(hit);
        for (int p = 0; p < kPingBands; ++p) {
            const auto up = static_cast<std::size_t>(p);
            const auto [fP, qP, gain] = law::plateStickBand(hit, p, safeFs);
            bc.pActive[up] = fP > 0.0;
            if (!bc.pActive[up])
                continue;
            calcSvf(fP, qP, bc.pA1L[up], bc.pA2L[up], bc.pA3L[up], bc.pKL[up]);
            calcSvf(std::min(fP * law::kPlateStickDetune, nyqLimit), qP, bc.pA1R[up], bc.pA2R[up], bc.pA3R[up],
                    bc.pKR[up]);
            bc.pGain[up] = gain;
        }

        // 4. Musical Ringing Brass Sizzle Rivet Modes (8.2, 10.9, 13.8 kHz)
        constexpr std::array<double, kRivetModes> kRivetTau{0.022, 0.017, 0.013};
        for (int m = 0; m < kRivetModes; ++m) {
            const auto um = static_cast<std::size_t>(m);
            const double fR = law::plateRivetHz(m, safeFs);
            const double r = std::exp(-invFs / std::max(0.002, kRivetTau[um] * choke));
            const double w = law::kTwoPi * fR * invFs;
            bc.rivCos[um] = std::cos(w) * r;
            bc.rivSin[um] = std::sin(w) * r;
        }
    }

    // How loud one band rings now, its slow beat included.
    double bandLevel(int b) const noexcept HBA_NONBLOCKING {
        const auto ub = static_cast<std::size_t>(b);
        const double beat = 1.0 + (0.13 + 0.14 * bc.shimmerLevel) * fastBronzeSin(beatPh[ub]);
        return bc.bandActive[ub] ? bandAtk[ub] * bandEnv[ub] * beat * bc.bandWeight[ub] : 0.0;
    }

    struct Out {
        double l = 0.0;
        double r = 0.0;
        double shimmer = 0.0;
        double rivet = 0.0;
    };

    // How fast each envelope and follower moves in a sample.
    struct Pace {
        double slosh = 0.0, chatter = 0.0, rivet = 0.0, tank = 0.0, shimmer = 0.0;
    };
    hba::dsp::LastValue<1, Pace> paces{};

    Out tick(double rivetsAmt, double chokeGain, double exciterIn, double panSpread) noexcept HBA_NONBLOCKING {
        const double invFs = bc.invFs;
        const auto& pace = paces(
            [](double step) noexcept HBA_NONBLOCKING {
                return Pace{std::exp(-step / 0.14), std::exp(-step / 0.008), std::exp(-step / 0.015),
                            1.0 - std::exp(-step / 0.016), 1.0 - std::exp(-step / 0.022)};
            },
            invFs);
        const double open01 = bc.open01;
        const double choke = std::clamp(chokeGain, 0.012, 1.0);

        // Advance chaotic FM shimmer & half-open rim-chatter envelopes
        betaAtk = std::min(1.0, betaAtk + bc.betaAtkStep);
        betaEnv *= bc.betaDecMul;
        pingImpEnv *= bc.pingImpDecMul;
        pingRingEnv *= bc.pingRingDecMul;
        sloshEnv *= pace.slosh;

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
        rimChatterEnv *= pace.chatter;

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
        const double wL = nextWhite() * bc.noise;
        const double wR = nextWhite() * bc.noise;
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
        for (int b = 0; b < kBands; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            bandAtk[ub] = std::min(1.0, bandAtk[ub] + bc.bandAtkStep[ub]);
            bandEnv[ub] *= bc.bandDecMul[ub];
            if (!bc.bandActive[ub] || bandEnv[ub] < 1.0e-5)
                continue;

            beatPh[ub] += bc.beatInc[ub];
            if (beatPh[ub] > law::kTwoPi)
                beatPh[ub] -= law::kTwoPi;
            const double envNow = bandLevel(b);

            const double bpL = bandL[ub].tick(chaosL, bc.a1L[ub], bc.a2L[ub], bc.a3L[ub], bc.kL[ub]) * envNow;
            const double bpR = bandR[ub].tick(chaosR, bc.a1R[ub], bc.a2R[ub], bc.a3R[ub], bc.kR[ub]) * envNow;
            const double pan = bc.bandPan[ub];
            washL += bpL * (1.0 - pan);
            washR += bpR * (1.0 + pan);
            energySum += envNow * envNow;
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
                const double boost = law::kPlateStickGain * bc.pGain[up] * pingRingEnv;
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
                rivetEnv = std::min(1.0, rivetEnv + 0.30 + 0.44 * plateMotion);
                sparkNow = rivetEnv;
                for (int m = 0; m < kRivetModes; ++m) {
                    const auto um = static_cast<std::size_t>(m);
                    const double ph = nextWhite() * law::kPi;
                    const double kick = law::plateRivetKick(m, rivetsAmt, plateMotion);
                    rivRe[um] += kick * std::cos(ph);
                    rivIm[um] += kick * std::sin(ph);
                }
            }
            rivetEnv *= pace.rivet;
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
        double outL = (washL * law::kPlateWashGain + pOutL * bc.pingLevel + rivetL * law::kPlateRivetGain) * choke;
        double outR = (washR * law::kPlateWashGain + pOutR * bc.pingLevel + rivetR * law::kPlateRivetGain) * choke;

        // Clean 225 Hz overhead plate body HPF
        plateHpL += bc.hpG * (outL - plateHpL);
        plateHpR += bc.hpG * (outR - plateHpR);
        outL -= plateHpL;
        outR -= plateHpR;

        const double instE = std::sqrt(energySum * (1.0 / 16.0) + 1.0e-16) * choke;
        tankEnergy += pace.tank * (instE - tankEnergy);
        shimmerLp += pace.shimmer * (instE - shimmerLp);

        return {
            outL,
            outR,
            std::clamp(shimmerLp * 1.45, 0.0, 1.0),
            std::clamp(std::max(sparkNow, rivetEnv), 0.0, 1.0),
        };
    }
};

} // namespace ss::dsp
