// SPDX-License-Identifier: AGPL-3.0-or-later
// Stochastic PhISEM Granular Shaker & Micro-Particle Engine:
// 6 physical shaker/rattle bodies, raised-sine wrist-throw acceleration envelope with natural back-flick,
// 3 resonant shell/grain modes, stereo bead scatter, and live 24-particle telemetry for the GPU Particle Chamber!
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
    double baseQ = 2.4;             // base resonator Q
    double rateScale = 1.0;         // collision probability density multiplier
    double decayScale = 1.0;        // gesture duration multiplier
};

inline constexpr std::array<ShakerBodySpec, static_cast<std::size_t>(ShakerModel::count)> kShakerSpecs{{
    // 0. Egg Shaker: crisp fine plastic beads in tight oval shell
    {{0.82, 1.24, 1.85}, {0.72, 1.00, 0.78}, 2.1, 1.45, 0.90},
    // 1. Cabasa: dense steel-bead chain scraping corrugated aluminum cylinder
    {{0.74, 1.16, 1.72}, {0.82, 1.00, 0.90}, 2.7, 2.05, 1.05},
    // 2. Tambourine: shimmering twin-brass jingles with ringing chime Q!
    {{0.68, 1.18, 1.76}, {0.78, 1.00, 0.95}, 6.2, 0.95, 1.35},
    // 3. Maraca: warm hollow gourd housing + dry wooden seeds
    {{0.54, 0.96, 1.56}, {1.00, 0.92, 0.58}, 2.4, 1.20, 1.10},
    // 4. Rainstick: slow cascading multi-grain interior trickle
    {{0.62, 1.08, 1.82}, {0.86, 1.00, 0.68}, 3.1, 0.85, 2.20},
    // 5. Glass Grit: crystalline micro-shard high-Q sparkle & IDM grain dust
    {{0.92, 1.52, 2.34}, {0.72, 1.00, 0.96}, 7.6, 1.25, 0.95},
}};

struct BiquadBand {
    double s1 = 0.0;
    double s2 = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        s1 = 0.0;
        s2 = 0.0;
    }

    double tick(double x, double fcHz, double q, double fs) noexcept HBA_NONBLOCKING {
        const double fc = std::clamp(fcHz, 80.0, fs * 0.44);
        const double qSafe = std::clamp(q, 0.6, 20.0);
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
        return v1 * std::sqrt(k);
    }
};

struct ShakerEngine {
    double fwdPhase = 1.0; // 0..1 raised-sine wrist throw gesture
    double fwdAmp = 0.0;
    double flickPendingVel = 0.0;
    double flickDelaySec = 0.0;
    double backPhase = 1.0;
    double backAmp = 0.0;
    double activitySmooth = 0.0;
    double grainLpL = 0.0;
    double grainLpR = 0.0;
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
        grainLpL = 0.0;
        grainLpR = 0.0;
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
        fwdAmp = std::min(1.3, v);
        if (flickAmt > 0.04) {
            // Natural wrist rebound back-flick following forward throw!
            flickPendingVel = v * (0.38 + 0.52 * std::clamp(flickAmt, 0.0, 1.0));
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
                backAmp = std::min(1.15, flickPendingVel);
                flickPendingVel = 0.0;
            }
        }

        // Smooth human wrist-throw arc (skewed raised sine: crisp swell, smooth natural decay!)
        const double durSec = std::max(0.022, decayMs * 0.001 * sp.decayScale);
        double fwdEnv = 0.0;
        if (fwdPhase < 1.0) {
            fwdPhase = std::min(1.0, fwdPhase + invFs / durSec);
            // Skew peak to ~24% of throw duration for authentic "shh-k!" forward wrist accent
            const double warped = std::pow(fwdPhase, 0.58);
            fwdEnv = fwdAmp * std::sin(law::kPi * warped);
        }
        double backEnv = 0.0;
        if (backPhase < 1.0) {
            backPhase = std::min(1.0, backPhase + invFs / (durSec * 0.78));
            const double warped = std::pow(backPhase, 0.65);
            backEnv = backAmp * std::sin(law::kPi * warped);
        }

        const double totalShake = std::min(1.4, fwdEnv + backEnv * 0.88);
        if (totalShake < 1.0e-5 && activitySmooth < 1.0e-5) {
            return {0.0, 0.0, 0.0};
        }

        // PhISEM stochastic Poisson particle collision arrival rate + fine continuous silk bed!
        const double effDensity = (0.18 + 0.82 * std::clamp(density01, 0.0, 1.0)) * sp.rateScale;
        const double ratePerSec = 1400.0 + 16500.0 * effDensity * effDensity;
        const double pCollide = std::clamp(ratePerSec * invFs * (0.24 + 0.76 * totalShake), 0.0, 0.90);

        double impL = nextWhite() * totalShake * 0.14 * effDensity; // fine continuous sand-silk friction bed
        double impR = nextWhite() * totalShake * 0.14 * effDensity;
        if (nextUniform() < pCollide) {
            const double amp = nextWhite() * totalShake * (0.58 + 0.58 / std::sqrt(0.45 + effDensity));
            const double pan = nextWhite() * 0.62 * std::clamp(panSpread, 0.0, 1.0);
            impL += amp * (1.0 - pan);
            impR += amp * (1.0 + pan);

            // Spawn visual bead spark for GPU Particle Chamber!
            const auto pi = static_cast<std::size_t>(nextParticle);
            nextParticle = (nextParticle + 1) % kTelemetryParticles;
            px[pi] = std::clamp(0.5f + static_cast<float>(pan * 0.58), 0.06f, 0.94f);
            py[pi] = 0.14f + 0.72f * static_cast<float>(nextUniform());
            pvx[pi] = static_cast<float>((fwdEnv >= backEnv ? 1.0 : -1.0) * (0.8 + 1.4 * totalShake));
            pvy[pi] = static_cast<float>(nextWhite() * 1.4);
            pAmp[pi] = std::clamp(static_cast<float>(std::abs(amp) * 0.85), 0.25f, 1.0f);
        }

        // Soften individual bead impulses slightly (14 kHz acoustic grain roll-off -> silky, zero harsh click!)
        const double lpA = 1.0 - std::exp(-law::kTwoPi * 13500.0 * invFs);
        grainLpL += lpA * (impL - grainLpL);
        grainLpR += lpA * (impR - grainLpR);

        // Pass particle impulse stream through the 3 physical housing/grain formants
        const double baseQ = sp.baseQ * (0.55 + 1.55 * std::clamp(res01, 0.0, 1.0));
        double sumL = 0.0;
        double sumR = 0.0;
        for (int b = 0; b < 3; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double fc = toneHz * sp.ratios[ub];
            sumL += resL[ub].tick(grainLpL, fc, baseQ, safeFs) * sp.gains[ub];
            sumR += resR[ub].tick(grainLpR, fc * 1.015, baseQ, safeFs) * sp.gains[ub];
        }

        const double smoothA = 1.0 - std::exp(-invFs / 0.018);
        activitySmooth += smoothA * (std::clamp(totalShake, 0.0, 1.0) - activitySmooth);
        return {sumL * 0.68, sumR * 0.68, activitySmooth};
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
