// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Acoustic PhISEM Granular Shaker & Micro-Particle Engine:
// 6 physically modeled studio shaker/rattle bodies, smooth gamma-pulse wrist-throw dynamics
// with acoustic hand-reversal crossfading and velocity-to-brightness, silky Gaussian micro-bead
// clusters (2-pole LP-smoothed, zero audio-rate bitcrush), Butterworth HPF + broadband/formant
// shell contour, dynamic cooling LPF, authentic Tambourine brass jingles + hoop thump, and
// live 24-particle GPU telemetry!
#pragma once

#include "ss/dsp_law.h"
#include "ss/telemetry.h"

#include <hba/dsp/last_value.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ss::dsp {

struct ShakerBodySpec {
    double hpfRatio = 0.55;         // clean acoustic HPF ratio relative to shakerTone (clears harsh low-mid static)
    std::array<double, 3> ratios{}; // 3 gentle shell/grain formant ratios relative to shakerTone
    std::array<double, 3> gains{};  // relative formant balance
    double baseQ = 1.6;             // bounded musical resonator Q (never chiptune-whistly)
    double bodyBlend = 0.42;        // blend between silky broadband HPF air and resonant shell formants
    double beadModHz = 210.0;       // smooth 2-pole LP cutoff for tactile moving-bead texture (never audio-rate AM!)
    double beadDepth = 0.24;        // organic bead-cluster envelope ripple depth
    double peakFrac = 0.22;         // wrist-throw impact peak position as fraction of decayMs
    double decayScale = 1.0;        // gesture duration multiplier
    double sparkleAmt = 0.12;       // delicate high-band micro-bead sparkle level
    double sparkleHz = 10800.0;     // micro-bead sparkle air center frequency
};

inline constexpr std::array<ShakerBodySpec, static_cast<std::size_t>(ShakerModel::count)> kShakerSpecs{{
    // 0. Egg Shaker: silky fine plastic beads inside smooth oval shell
    {0.58, {0.86, 1.38, 2.04}, {0.55, 1.00, 0.72}, 1.35, 0.38, 195.0, 0.22, 0.22, 0.84, 0.08, 10400.0},
    // 1. Cabasa: tight fine steel-bead chain scraping corrugated aluminum cylinder
    {0.66, {0.82, 1.36, 2.02}, {0.58, 1.00, 0.90}, 1.55, 0.42, 300.0, 0.26, 0.18, 0.88, 0.20, 11800.0},
    // 2. Tambourine: airy brass/sand shake bed + crisp coupled twin brass jingles + subtle wood hoop
    {0.56, {0.90, 1.44, 2.04}, {0.54, 1.00, 0.88}, 2.05, 0.42, 215.0, 0.20, 0.15, 1.18, 0.12, 11600.0},
    // 3. Maraca: warm dry hollow wooden gourd housing + dry wooden seeds
    {0.34, {0.48, 0.94, 1.62}, {0.92, 1.00, 0.50}, 1.65, 0.52, 165.0, 0.26, 0.28, 0.96, 0.06, 8600.0},
    // 4. Rainstick: slow cascading multi-grain bamboo tube trickle
    {0.38, {0.60, 1.16, 1.92}, {0.78, 1.00, 0.62}, 1.80, 0.48, 105.0, 0.34, 0.28, 1.92, 0.15, 8200.0},
    // 5. Glass Grit: delicate crystalline high-end micro-sparkle (bounded Q, zero chiptune chirp)
    {0.64, {0.92, 1.50, 2.22}, {0.58, 1.00, 0.86}, 2.55, 0.48, 255.0, 0.26, 0.17, 0.88, 0.22, 12400.0},
}};

// Clean TPT State-Variable Filter (exact 0 dB unity bandpass peak + 2-pole Butterworth HPF).
struct ShakerSvf {
    double s1 = 0.0;
    double s2 = 0.0;
    hba::dsp::LastTan warp{};

    void reset() noexcept HBA_NONBLOCKING {
        s1 = 0.0;
        s2 = 0.0;
    }

    double tickBp(double x, double fcHz, double q, double fs) noexcept HBA_NONBLOCKING {
        const double fc = std::clamp(fcHz, 120.0, fs * 0.44);
        const double qSafe = std::clamp(q, 0.6, 8.0);
        const double g = warp(law::kPi * fc / fs);
        const double k = 1.0 / qSafe;
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        const double v3 = x - s2;
        const double v1 = a1 * s1 + a2 * v3;
        const double v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return k * v1; // Exact 0 dB peak gain regardless of Q!
    }

    double tickHp(double x, double fcHz, double fs) noexcept HBA_NONBLOCKING {
        const double fc = std::clamp(fcHz, 120.0, fs * 0.42);
        const double g = warp(law::kPi * fc / fs);
        constexpr double k = 1.41421356237; // Butterworth Q = 0.7071
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        const double v3 = x - s2;
        const double v1 = a1 * s1 + a2 * v3;
        const double v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return x - k * v1 - v2;
    }
};

struct ShakerEngine {
    static constexpr int kJingleModes = 6;
    static constexpr double kPulseLength = 2.8; // of a stroke, in its durations

    // Gamma-pulse forward throw & natural rebound back-flick
    double fwdTime = 999.0;
    double fwdDur = 0.09;
    double fwdEnd = 0.0;
    double fwdVel = 0.0;
    double flickPendingVel = 0.0;
    double flickDelaySec = 0.0;
    double backTime = 999.0;
    double backDur = 0.07;
    double backEnd = 0.0;
    double backVel = 0.0;
    double handDamp = 1.0;
    bool reversing = false;
    double activitySmooth = 0.0;

    // 2-pole LP-smoothed stochastic bead-cluster texture modulators (silky micro-grain, zero audio-rate AM!)
    double modLp1L = 0.0;
    double modLp2L = 0.0;
    double modLp1R = 0.0;
    double modLp2R = 0.0;

    // Soft high-band micro-bead sparkle droplets (1.4 ms soft envelope, never hard-clipped)
    double spkEnvL = 0.0;
    double spkEnvR = 0.0;

    // Dynamic acoustic cooling LPF (bright bead peak -> warm settling tail)
    double coolLpL = 0.0;
    double coolLpR = 0.0;

    // Dual-physics Tambourine wooden frame thump + 6 paired brass jingle modes
    double hoopRe = 0.0;
    double hoopIm = 0.0;
    std::array<double, kJingleModes> jRe{};
    std::array<double, kJingleModes> jIm{};

    // Clean Butterworth HPF + 3 shell formants + delicate high sparkle bandpass (stereo)
    ShakerSvf hpL{};
    ShakerSvf hpR{};
    std::array<ShakerSvf, 3> resL{};
    std::array<ShakerSvf, 3> resR{};
    ShakerSvf spkL{};
    ShakerSvf spkR{};
    std::uint32_t rng = 0x3c91a72du;

    // Live 2D particle coordinates for the GPU Particle Chamber!
    std::array<float, kTelemetryParticles> px{};
    std::array<float, kTelemetryParticles> py{};
    std::array<float, kTelemetryParticles> pvx{};
    std::array<float, kTelemetryParticles> pvy{};
    std::array<float, kTelemetryParticles> pAmp{};
    int nextParticle = 0;

    void reset(std::uint32_t seed = 0x3c91a72du) noexcept HBA_NONBLOCKING {
        fwdTime = 999.0;
        fwdDur = 0.09;
        fwdVel = 0.0;
        flickPendingVel = 0.0;
        flickDelaySec = 0.0;
        backTime = 999.0;
        backDur = 0.07;
        backVel = 0.0;
        handDamp = 1.0;
        reversing = false;
        activitySmooth = 0.0;
        modLp1L = 0.0;
        modLp2L = 0.0;
        modLp1R = 0.0;
        modLp2R = 0.0;
        spkEnvL = 0.0;
        spkEnvR = 0.0;
        coolLpL = 0.0;
        coolLpR = 0.0;
        hoopRe = 0.0;
        hoopIm = 0.0;
        for (int i = 0; i < kJingleModes; ++i) {
            jRe[static_cast<std::size_t>(i)] = 0.0;
            jIm[static_cast<std::size_t>(i)] = 0.0;
        }
        hpL.reset();
        hpR.reset();
        spkL.reset();
        spkR.reset();
        for (int i = 0; i < 3; ++i) {
            resL[static_cast<std::size_t>(i)].reset();
            resR[static_cast<std::size_t>(i)].reset();
        }
        rng = seed ? seed : 0x3c91a72du;
        for (int i = 0; i < kTelemetryParticles; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            px[ui] = 0.15f + 0.70f * static_cast<float>((i * 37) % 100) * 0.01f;
            py[ui] = 0.20f + 0.60f * static_cast<float>((i * 53) % 100) * 0.01f;
            pvx[ui] = 0.0f;
            pvy[ui] = 0.0f;
            pAmp[ui] = 0.0f;
        }
        nextParticle = 0;
    }

    void silence() noexcept HBA_NONBLOCKING {
        fwdTime = 999.0;
        fwdVel = 0.0;
        backTime = 999.0;
        backVel = 0.0;
        flickPendingVel = 0.0;
        flickDelaySec = 0.0;
        handDamp = 0.0;
        reversing = false;
        activitySmooth = 0.0;
    }

    // Physical hand-reversal crossfade when the next consecutive shaker stroke begins on the same hand:
    // smoothly damps the previous stroke over ~18 ms and cancels its stale un-fired rebound flick!
    void beginHandReversal() noexcept HBA_NONBLOCKING {
        reversing = true;
        flickPendingVel = 0.0;
    }

    [[nodiscard]] bool isActive() const noexcept HBA_NONBLOCKING {
        return (fwdTime < fwdEnd && fwdVel > 1.0e-4) || (backTime < backEnd && backVel > 1.0e-4) ||
               flickPendingVel > 1.0e-3 || activitySmooth > 1.0e-4;
    }

    double nextWhite() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<double>(rng >> 8) * (1.0 / 8388608.0)) - 1.0;
    }

    double nextUniform() noexcept HBA_NONBLOCKING { return 0.5 * (nextWhite() + 1.0); }

    // Smooth 4-uniform Gaussian noise (std ~= 1.0, soft natural tails without harsh uniform-noise edge)
    double nextGaussian() noexcept HBA_NONBLOCKING {
        return (nextWhite() + nextWhite() + nextWhite() + nextWhite()) * 0.52;
    }

    void trigger(double velocity, double decayMs, double flickAmt) noexcept HBA_NONBLOCKING {
        const double v = std::clamp(velocity, 0.05, 1.0);
        fwdTime = 0.0;
        fwdDur = std::max(0.028, decayMs * 0.001 * (0.76 + 0.34 * v));
        fwdEnd = fwdDur * kPulseLength;
        fwdVel = v;
        handDamp = 1.0;
        reversing = false;
        hoopRe += v * v * 0.28;
        if (flickAmt > 0.04) {
            // Natural softer wrist rebound back-flick following the forward stroke
            flickPendingVel = v * (0.20 + 0.34 * std::clamp(flickAmt, 0.0, 1.0));
            flickDelaySec = std::clamp(fwdDur * 0.56, 0.032, 0.092);
        } else {
            flickPendingVel = 0.0;
            flickDelaySec = 0.0;
        }
    }

    // Smooth gamma-distribution wrist-throw pulse: exact 0 onset, exact 1.0 peak at t = dur * peakFrac,
    // and graceful exponential settling tail (zero flat-top, zero audio-rate gating!)
    static double gammaPulse(double t, double dur, double vel, double peakFrac, bool rounder) noexcept HBA_NONBLOCKING {
        if (t < 0.0 || t > dur * kPulseLength || vel < 1.0e-4)
            return 0.0;
        const double tPk = std::max(0.005, dur * peakFrac);
        const double x = t / tPk;
        const double dyn = vel * std::sqrt(vel); // v^1.5 musical dynamic range between ghosts and accents!
        if (rounder)
            return (x * x * x) * std::exp(3.0 * (1.0 - x)) * dyn;
        return (x * x) * std::exp(2.0 * (1.0 - x)) * dyn;
    }

    struct Out {
        double l = 0.0;
        double r = 0.0;
        double activity = 0.0;
    };

    // What the shaker plays at one setting, kept until it moves: poles, decays and each ringing mode's turn a sample.
    struct Turn {
        double c = 1.0, s = 0.0;
    };
    static Turn turning(double w, double decay) noexcept HBA_NONBLOCKING {
        const double r = std::exp(decay);
        return {std::cos(w) * r, std::sin(w) * r};
    }
    hba::dsp::LastExp modPole{}, sparkDecay{}, activityPole{};
    hba::dsp::LastValue<2, Turn> hoopTurn{};
    std::array<hba::dsp::LastValue<2, Turn>, kJingleModes> jingleTurn{};

    Out tick(double fs, ShakerModel model, double density01, double toneHz, double res01, double decayMs,
             double panSpread) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);
        const double invFs = 1.0 / safeFs;
        const auto mi = static_cast<std::size_t>(std::clamp(static_cast<int>(model), 0, 5));
        const auto& sp = kShakerSpecs[mi];
        const double dens = std::clamp(density01, 0.0, 1.0);
        const double res = std::clamp(res01, 0.0, 1.0);
        const double spread = std::clamp(panSpread, 0.0, 1.0);
        const double safeTone = std::clamp(toneHz, 1200.0, safeFs * 0.36);

        if (reversing)
            handDamp *= std::exp(-invFs / 0.018);

        if (flickPendingVel > 0.001) {
            flickDelaySec -= invFs;
            if (flickDelaySec <= 0.0) {
                backTime = 0.0;
                backDur = std::max(0.024, fwdDur * 0.74);
                backVel = std::min(0.85, flickPendingVel);
                flickPendingVel = 0.0;
            }
        }

        // Scale duration smoothly with live decayMs & model physics
        const double liveScale = sp.decayScale * std::clamp(decayMs / std::max(28.0, fwdDur * 1000.0), 0.55, 1.85);
        const double effFwdDur = std::max(0.026, fwdDur * liveScale);
        const double effBackDur = std::max(0.022, backDur * liveScale);
        fwdEnd = effFwdDur * kPulseLength;
        backEnd = effBackDur * kPulseLength;
        const bool isMaraca = (model == ShakerModel::maraca);
        const bool isTamb = (model == ShakerModel::tambourine);

        const double fwdEnv = gammaPulse(fwdTime, effFwdDur, fwdVel, sp.peakFrac, isMaraca);
        if (fwdTime < effFwdDur * 2.9)
            fwdTime += invFs;

        const double backEnv = gammaPulse(backTime, effBackDur, backVel, sp.peakFrac * 1.15, false);
        if (backTime < effBackDur * 2.9)
            backTime += invFs;

        const double totalEnv = (fwdEnv + backEnv * 0.78) * handDamp;
        if (totalEnv < 1.0e-5 && activitySmooth < 1.0e-5 && !isTamb) {
            return {0.0, 0.0, 0.0};
        }

        // 1. Silky stereo Gaussian micro-bead carrier (subtle center cohesion + natural stereo width)
        const double beads = hba::dsp::noiseRateScale(safeFs);
        const double gCenter = beads * nextGaussian();
        const double wSide = 0.55 + 0.35 * spread;
        const double wMid = std::sqrt(std::max(0.05, 1.0 - wSide * wSide));
        const double gL = wMid * gCenter + wSide * beads * nextGaussian();
        const double gR = wMid * gCenter + wSide * beads * nextGaussian();

        // 2. Smooth 2-pole LP-filtered stochastic bead-cluster modulation (100..420 Hz, ZERO audio-rate bitcrush!)
        const double modCut = sp.beadModHz * (0.65 + 0.85 * dens);
        const double modA = 1.0 - modPole(-law::kTwoPi * modCut * invFs);
        modLp1L += modA * (nextGaussian() - modLp1L);
        modLp2L += modA * (modLp1L - modLp2L);
        modLp1R += modA * (nextGaussian() - modLp1R);
        modLp2R += modA * (modLp1R - modLp2R);
        const double modNorm = std::sqrt(safeFs / std::max(modCut, 40.0)) * 0.14;
        const double rippleDepth = sp.beadDepth * (1.28 - 0.56 * dens); // denser = silkier, sparser = more beaded!
        const double texL = std::max(0.35, 1.0 + rippleDepth * std::clamp(modLp2L * modNorm, -1.8, 1.8));
        const double texR = std::max(0.35, 1.0 + rippleDepth * std::clamp(modLp2R * modNorm, -1.8, 1.8));

        // 3. Delicate high-band micro-bead sparkle droplets (1.4 ms soft envelope, never flat-clamped!)
        const double spkDamp = sparkDecay(-invFs / 0.0014);
        spkEnvL *= spkDamp;
        spkEnvR *= spkDamp;
        const double spkRate = (380.0 + 2200.0 * dens) * invFs * std::min(1.0, totalEnv * 1.45);
        double jingleSpark = 0.0;
        if (nextUniform() < spkRate) {
            const double pan = nextWhite() * 0.58 * spread;
            const double amp = 0.30 * std::min(1.0, totalEnv) / std::sqrt(0.42 + dens);
            spkEnvL = std::min(0.85, spkEnvL + amp * (1.0 - pan));
            spkEnvR = std::min(0.85, spkEnvR + amp * (1.0 + pan));
            jingleSpark = amp * nextGaussian();

            // Spawn live visual bead spark for the GPU Particle Chamber!
            const auto pi = static_cast<std::size_t>(nextParticle);
            nextParticle = (nextParticle + 1) % kTelemetryParticles;
            px[pi] = std::clamp(0.5f + static_cast<float>(pan * 0.62), 0.06f, 0.94f);
            py[pi] = 0.14f + 0.72f * static_cast<float>(nextUniform());
            pvx[pi] = static_cast<float>((fwdEnv >= backEnv ? 1.0 : -1.0) * (0.7 + 1.5 * totalEnv));
            pvy[pi] = static_cast<float>(nextWhite() * 1.4);
            pAmp[pi] = std::clamp(static_cast<float>(totalEnv * 0.95), 0.22f, 1.0f);
        }

        const double driveL = gL * totalEnv * texL;
        const double driveR = gR * totalEnv * texR;

        // 4. Studio condenser-mic acoustic body contour:
        // Clean 2-pole Butterworth HPF strips harsh low-mid static -> blend silky broadband air + 3 gentle formants!
        const double hpfHz = std::clamp(safeTone * sp.hpfRatio, 360.0, safeFs * 0.36);
        const double hL = hpL.tickHp(driveL, hpfHz, safeFs);
        const double hR = hpR.tickHp(driveR, hpfHz * (1.0 + 0.022 * spread), safeFs);

        const double qEff = sp.baseQ * (0.68 + 0.92 * res);
        const double dynTone = safeTone * (0.86 + 0.24 * std::min(1.0, totalEnv * 1.25));
        double formL = 0.0;
        double formR = 0.0;
        for (int b = 0; b < 3; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double fc = std::min(dynTone * sp.ratios[ub], safeFs * 0.43);
            formL += resL[ub].tickBp(hL, fc, qEff, safeFs) * sp.gains[ub];
            formR += resR[ub].tickBp(hR, fc * (1.0 + 0.020 * spread), qEff, safeFs) * sp.gains[ub];
        }
        formL *= 0.45;
        formR *= 0.45;

        const double blend = std::clamp(sp.bodyBlend + 0.18 * (res - 0.4), 0.22, 0.76);
        double outL = hL * (1.0 - blend) * 0.66 + formL * blend;
        double outR = hR * (1.0 - blend) * 0.66 + formR * blend;

        // Add subtle high-air micro-bead sparkle where the model carries fine metallic/bamboo/glass beads
        if (sp.sparkleAmt > 0.005 && (spkEnvL + spkEnvR) > 1.0e-5) {
            const double sHz = std::min(sp.sparkleHz * (safeTone / 5800.0), safeFs * 0.43);
            outL += spkL.tickBp(gL * spkEnvL, sHz, 1.8, safeFs) * sp.sparkleAmt;
            outR += spkR.tickBp(gR * spkEnvR, sHz * 1.028, 1.8, safeFs) * sp.sparkleAmt;
        }

        // 5. Dual-Physics Tambourine: subtle warm wooden hoop thump + 6 short stereo brass jingle pairs!
        if (isTamb) {
            const double hw = law::kTwoPi * 330.0 * invFs;
            const auto& hoop = hoopTurn(turning, hw, -invFs / 0.011);
            const double hc = hoop.c;
            const double hs = hoop.s;
            const double nhRe = hc * hoopRe - hs * hoopIm;
            const double nhIm = hs * hoopRe + hc * hoopIm;
            hoopRe = nhRe;
            hoopIm = nhIm;

            constexpr std::array<double, kJingleModes> kJingleHz{6240.0, 7490.0, 8860.0, 10320.0, 12180.0, 14250.0};
            const double jScale = std::clamp(safeTone / 5400.0, 0.72, 1.32);
            const double jTau = std::clamp(0.016 + 0.028 * res, 0.014, 0.046);
            // A jingle rings on every sample of the beads, so each counts for its own length.
            const double jDrive = 0.0042 * 48000.0 * invFs;
            double jL = 0.0;
            double jR = 0.0;
            for (int m = 0; m < kJingleModes; ++m) {
                const auto um = static_cast<std::size_t>(m);
                const double fJ = std::min(kJingleHz[um] * jScale, safeFs * 0.43);
                const double wJ = law::kTwoPi * fJ * invFs;
                const auto& jingle =
                    jingleTurn[um](turning, wJ, -invFs / (jTau / (1.0 + 0.16 * static_cast<double>(m))));
                const double cJ = jingle.c;
                const double sJ = jingle.s;
                const double ex = (jingleSpark * 0.018 + ((m & 1) ? driveR : driveL) * jDrive);
                const double nr = cJ * jRe[um] - sJ * jIm[um] + ex;
                const double ni = sJ * jRe[um] + cJ * jIm[um];
                jRe[um] = nr;
                jIm[um] = ni;
                const double pJ = ((m & 1) ? 0.36 : -0.36) * spread;
                jL += nr * (1.0 - pJ);
                jR += nr * (1.0 + pJ);
            }
            outL = outL * 0.84 + jL * 0.24 + hoopRe * 0.09;
            outR = outR * 0.84 + jR * 0.24 + hoopRe * 0.09;
        }

        // 6. Dynamic acoustic cooling LPF (15.8 kHz crisp bead sheen at peak -> 9.0 kHz warm settle in tail)
        const double coolHz = std::min(9000.0 + 6800.0 * std::min(1.0, totalEnv * 1.25), safeFs * 0.44);
        const double coolA = 1.0 - std::exp(-law::kTwoPi * coolHz * invFs);
        coolLpL += coolA * (outL - coolLpL);
        coolLpR += coolA * (outR - coolLpR);

        const double smoothA = 1.0 - activityPole(-invFs / 0.018);
        activitySmooth += smoothA * (std::clamp(totalEnv, 0.0, 1.0) - activitySmooth);
        return {coolLpL * 0.78, coolLpR * 0.78, activitySmooth};
    }

    // Advance 24 particle visual coordinates once per audio block (zero overhead at audio rate!)
    void stepParticleVisuals(double dtSec) noexcept HBA_NONBLOCKING {
        const float dt = static_cast<float>(std::clamp(dtSec, 0.0, 0.05));
        const float damp = std::exp(-dt * 4.2f);
        for (int i = 0; i < kTelemetryParticles; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            if (pAmp[ui] <= 0.002f) {
                pAmp[ui] = 0.0f;
                continue;
            }
            px[ui] += pvx[ui] * dt;
            py[ui] += pvy[ui] * dt;
            if (px[ui] < 0.05f || px[ui] > 0.95f) {
                pvx[ui] = -pvx[ui] * 0.72f;
                px[ui] = std::clamp(px[ui], 0.05f, 0.95f);
            }
            if (py[ui] < 0.08f || py[ui] > 0.92f) {
                pvy[ui] = -pvy[ui] * 0.72f;
                py[ui] = std::clamp(py[ui], 0.08f, 0.92f);
            }
            pvx[ui] *= damp;
            pvy[ui] *= damp;
            pAmp[ui] *= std::exp(-dt * 3.8f);
        }
    }
};

} // namespace ss::dsp
