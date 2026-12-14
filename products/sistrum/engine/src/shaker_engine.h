// SPDX-License-Identifier: AGPL-3.0-or-later
// Stochastic PhISEM Granular Shaker & Micro-Particle Engine:
// 6 physical shaker/rattle bodies, raised-sine wrist-throw acceleration with natural back-flick,
// unity-gain shell formants, authentic dual-physics Tambourine brass jingles + hoop thump,
// damped micro-grain bead collisions, stereo scatter, and live 24-particle telemetry!
#pragma once

#include "ss/dsp_law.h"
#include "ss/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ss::dsp {

struct ShakerBodySpec {
    std::array<double, 3> ratios{}; // 3 resonant shell/grain formant ratios relative to shakerTone
    std::array<double, 3> gains{};  // relative formant balance
    double baseQ = 2.0;             // base resonator Q
    double rateScale = 1.0;         // collision probability density multiplier
    double decayScale = 1.0;        // gesture duration multiplier
    double silkBed = 0.24;          // continuous micro-friction bed ratio
};

inline constexpr std::array<ShakerBodySpec, static_cast<std::size_t>(ShakerModel::count)> kShakerSpecs{{
    // 0. Egg Shaker: fine silky plastic beads inside oval shell (4.4 / 7.8 / 11.8 kHz around 5.8 kHz)
    {{0.78, 1.32, 1.98}, {0.62, 1.00, 0.72}, 1.75, 1.65, 0.88, 0.30},
    // 1. Cabasa: high-density steel-bead chain scraping corrugated aluminum cylinder
    {{0.70, 1.24, 1.92}, {0.72, 1.00, 0.84}, 2.10, 1.95, 1.02, 0.28},
    // 2. Tambourine: wooden frame + paired twin brass jingles (coupled jingle bank added below!)
    {{0.86, 1.38, 1.96}, {0.65, 1.00, 0.88}, 3.60, 1.15, 1.28, 0.20},
    // 3. Maraca: warm hollow wooden gourd housing + dry wooden seeds
    {{0.44, 0.88, 1.54}, {1.00, 0.92, 0.56}, 2.15, 1.30, 1.08, 0.22},
    // 4. Rainstick: slow cascading multi-grain bamboo tube trickle
    {{0.56, 1.12, 1.88}, {0.78, 1.00, 0.64}, 2.40, 0.95, 2.10, 0.26},
    // 5. Glass Grit: crystalline high-Q micro-shard sparkle & organic grain dust
    {{0.88, 1.48, 2.24}, {0.68, 1.00, 0.86}, 5.20, 1.35, 0.94, 0.16},
}};

// Unity-gain TPT SVF bandpass (0 dB peak gain at any Q — eliminates high-Q resonance overload!)
struct BiquadBand {
    double s1 = 0.0;
    double s2 = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        s1 = 0.0;
        s2 = 0.0;
    }

    double tick(double x, double fcHz, double q, double fs) noexcept HBA_NONBLOCKING {
        const double fc = std::clamp(fcHz, 120.0, fs * 0.44);
        const double qSafe = std::clamp(q, 0.6, 18.0);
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
        return k * v1; // Exact 0 dB peak gain regardless of Q!
    }
};

struct ShakerEngine {
    static constexpr int kJingleModes = 6;

    double fwdPhase = 1.0; // 0..1 raised-sine wrist throw gesture
    double fwdAmp = 0.0;
    double flickPendingVel = 0.0;
    double flickDelaySec = 0.0;
    double backPhase = 1.0;
    double backAmp = 0.0;
    double activitySmooth = 0.0;

    // Damped micro-grain impulse envelopes (eliminates harsh 1-sample clickiness)
    double grainEnvL = 0.0;
    double grainEnvR = 0.0;
    double grainLpL = 0.0;
    double grainLpR = 0.0;

    // Authentic Tambourine wooden frame thump + 6 shimmering stereo brass jingle modes
    double hoopRe = 0.0;
    double hoopIm = 0.0;
    std::array<double, kJingleModes> jRe{};
    std::array<double, kJingleModes> jIm{};

    std::array<BiquadBand, 3> resL{};
    std::array<BiquadBand, 3> resR{};
    std::uint32_t rng = 0x3c91a72du;

    // Live 2D particle coordinates for the GPU Particle Chamber!
    std::array<float, kTelemetryParticles> px{};
    std::array<float, kTelemetryParticles> py{};
    std::array<float, kTelemetryParticles> pvx{};
    std::array<float, kTelemetryParticles> pvy{};
    std::array<float, kTelemetryParticles> pAmp{};
    int nextParticle = 0;

    void reset(std::uint32_t seed = 0x3c91a72du) noexcept HBA_NONBLOCKING {
        fwdPhase = 1.0;
        fwdAmp = 0.0;
        flickPendingVel = 0.0;
        flickDelaySec = 0.0;
        backPhase = 1.0;
        backAmp = 0.0;
        activitySmooth = 0.0;
        grainEnvL = 0.0;
        grainEnvR = 0.0;
        grainLpL = 0.0;
        grainLpR = 0.0;
        hoopRe = 0.0;
        hoopIm = 0.0;
        for (int i = 0; i < kJingleModes; ++i) {
            jRe[static_cast<std::size_t>(i)] = 0.0;
            jIm[static_cast<std::size_t>(i)] = 0.0;
        }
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

    double nextWhite() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<double>(rng >> 8) * (1.0 / 8388608.0)) - 1.0;
    }

    double nextUniform() noexcept HBA_NONBLOCKING { return 0.5 * (nextWhite() + 1.0); }

    void trigger(double velocity, double decayMs, double flickAmt) noexcept HBA_NONBLOCKING {
        const double v = std::clamp(velocity, 0.05, 1.0);
        fwdPhase = 0.0;
        fwdAmp = std::min(1.15, v);
        hoopRe += v * 0.32;
        if (flickAmt > 0.04) {
            // Natural wrist rebound back-flick following forward throw!
            flickPendingVel = v * (0.34 + 0.48 * std::clamp(flickAmt, 0.0, 1.0));
            flickDelaySec = std::clamp(decayMs * 0.00055, 0.026, 0.095);
        } else {
            flickPendingVel = 0.0;
            flickDelaySec = 0.0;
        }
    }

    struct Out {
        double l = 0.0;
        double r = 0.0;
        double activity = 0.0;
    };

    Out tick(double fs, ShakerModel model, double density01, double toneHz, double res01, double decayMs,
             double panSpread) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);
        const double invFs = 1.0 / safeFs;
        const auto mi = static_cast<std::size_t>(std::clamp(static_cast<int>(model), 0, 5));
        const auto& sp = kShakerSpecs[mi];

        if (flickPendingVel > 0.001) {
            flickDelaySec -= invFs;
            if (flickDelaySec <= 0.0) {
                backPhase = 0.0;
                backAmp = std::min(1.0, flickPendingVel);
                flickPendingVel = 0.0;
            }
        }

        // Smooth human wrist-throw arc (skewed raised sine: natural swell & smooth decay!)
        const double durSec = std::max(0.022, decayMs * 0.001 * sp.decayScale);
        double fwdEnv = 0.0;
        if (fwdPhase < 1.0) {
            fwdPhase = std::min(1.0, fwdPhase + invFs / durSec);
            // Maracas peak slightly later as seeds collect and strike the far gourd wall
            const double skew = (model == ShakerModel::maraca) ? 0.72 : 0.56;
            const double warped = std::pow(fwdPhase, skew);
            fwdEnv = fwdAmp * std::sin(law::kPi * warped);
        }
        double backEnv = 0.0;
        if (backPhase < 1.0) {
            backPhase = std::min(1.0, backPhase + invFs / (durSec * 0.76));
            const double warped = std::pow(backPhase, 0.65);
            backEnv = backAmp * std::sin(law::kPi * warped);
        }

        const double totalShake = std::min(1.25, fwdEnv + backEnv * 0.82);
        const bool isTamb = (model == ShakerModel::tambourine);
        if (totalShake < 1.0e-5 && activitySmooth < 1.0e-5 && !isTamb) {
            return {0.0, 0.0, 0.0};
        }

        // PhISEM stochastic Poisson particle collision stream with damped micro-grain envelopes
        const double effDensity = (0.20 + 0.80 * std::clamp(density01, 0.0, 1.0)) * sp.rateScale;
        const double ratePerSec = 1800.0 + 18500.0 * effDensity * effDensity;
        const double pCollide = std::clamp(ratePerSec * invFs * (0.20 + 0.80 * totalShake), 0.0, 0.92);

        const double grainDamp = std::exp(-invFs / 0.00038);
        grainEnvL *= grainDamp;
        grainEnvR *= grainDamp;

        double jingleExcite = 0.0;
        if (nextUniform() < pCollide) {
            const double amp = totalShake * (0.48 + 0.42 / std::sqrt(0.55 + effDensity));
            const double pan = nextWhite() * 0.56 * std::clamp(panSpread, 0.0, 1.0);
            grainEnvL = std::min(1.6, grainEnvL + amp * (1.0 - pan));
            grainEnvR = std::min(1.6, grainEnvR + amp * (1.0 + pan));
            jingleExcite = amp * nextWhite();

            // Spawn visual bead spark for GPU Particle Chamber!
            const auto pi = static_cast<std::size_t>(nextParticle);
            nextParticle = (nextParticle + 1) % kTelemetryParticles;
            px[pi] = std::clamp(0.5f + static_cast<float>(pan * 0.58), 0.06f, 0.94f);
            py[pi] = 0.14f + 0.72f * static_cast<float>(nextUniform());
            pvx[pi] = static_cast<float>((fwdEnv >= backEnv ? 1.0 : -1.0) * (0.8 + 1.4 * totalShake));
            pvy[pi] = static_cast<float>(nextWhite() * 1.4);
            pAmp[pi] = std::clamp(static_cast<float>(amp * 0.85), 0.22f, 1.0f);
        }

        // Silky continuous sand-friction bed + micro-grain burst carrier (clean tactile texture, zero crackle!)
        const double nL = nextWhite();
        const double nR = nextWhite();
        const double silk = totalShake * sp.silkBed * (0.65 + 0.35 * effDensity);
        const double rawL = nL * (silk + grainEnvL * 0.62);
        const double rawR = nR * (silk + grainEnvR * 0.62);

        // Acoustic grain softening roll-off (14.5 kHz) so beads sound silky and natural
        const double lpA = 1.0 - std::exp(-law::kTwoPi * 14500.0 * invFs);
        grainLpL += lpA * (rawL - grainLpL);
        grainLpR += lpA * (rawR - grainLpR);

        // Pass grain stream through the 3 unity-gain physical shell/cavity formants
        const double baseQ = sp.baseQ * (0.55 + 1.55 * std::clamp(res01, 0.0, 1.0));
        double sumL = 0.0;
        double sumR = 0.0;
        for (int b = 0; b < 3; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double fc = toneHz * sp.ratios[ub];
            sumL += resL[ub].tick(grainLpL, fc, baseQ, safeFs) * sp.gains[ub];
            sumR += resR[ub].tick(grainLpR, fc * 1.016, baseQ, safeFs) * sp.gains[ub];
        }

        // Dual-Physics Tambourine: subtle wooden hoop resonance + short, crisp colliding brass jingle pairs!
        if (isTamb) {
            // Subtle warm wooden frame thump (340 Hz, 11 ms decay)
            const double hw = law::kTwoPi * 340.0 * invFs;
            const double hr = std::exp(-invFs / 0.011);
            const double hc = std::cos(hw) * hr;
            const double hs = std::sin(hw) * hr;
            const double nhRe = hc * hoopRe - hs * hoopIm;
            const double nhIm = hs * hoopRe + hc * hoopIm;
            hoopRe = nhRe;
            hoopIm = nhIm;

            // 6 short colliding brass jingle modes (6.2..14.4 kHz, 18..48 ms physical pair-damped decay — zero
            // whistle!)
            constexpr std::array<double, kJingleModes> kJingleHz{6240.0, 7490.0, 8860.0, 10320.0, 12180.0, 14250.0};
            const double jScale = std::clamp(toneHz / 5200.0, 0.72, 1.35);
            const double jTau = std::clamp(0.018 + 0.032 * std::clamp(res01, 0.0, 1.0), 0.016, 0.052);
            double jL = 0.0;
            double jR = 0.0;
            for (int m = 0; m < kJingleModes; ++m) {
                const auto um = static_cast<std::size_t>(m);
                const double fJ = std::min(kJingleHz[um] * jScale, safeFs * 0.43);
                const double wJ = law::kTwoPi * fJ * invFs;
                const double rJ = std::exp(-invFs / (jTau / (1.0 + 0.16 * static_cast<double>(m))));
                const double cJ = std::cos(wJ) * rJ;
                const double sJ = std::sin(wJ) * rJ;
                const double ex = (jingleExcite * 0.022 + ((m & 1) ? nR : nL) * totalShake * 0.0032);
                const double nr = cJ * jRe[um] - sJ * jIm[um] + ex;
                const double ni = sJ * jRe[um] + cJ * jIm[um];
                jRe[um] = nr;
                jIm[um] = ni;
                const double pJ = ((m & 1) ? 0.38 : -0.38) * panSpread;
                jL += nr * (1.0 - pJ);
                jR += nr * (1.0 + pJ);
            }
            sumL = sumL * 0.86 + jL * 0.22 + hoopRe * 0.11;
            sumR = sumR * 0.86 + jR * 0.22 + hoopRe * 0.11;
        }

        const double smoothA = 1.0 - std::exp(-invFs / 0.018);
        activitySmooth += smoothA * (std::clamp(totalShake, 0.0, 1.0) - activitySmooth);
        return {sumL * 0.85, sumR * 0.85, activitySmooth};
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
