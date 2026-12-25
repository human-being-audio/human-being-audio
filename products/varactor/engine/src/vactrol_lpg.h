// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Nonlinear Cadmium-Sulfide (CdS) Vactrol 292e Low-Pass Gate:
//   - Fast LED strike rise (~2.2 ms) + dual-exponential photoresistor dark recovery (v_fast + slow trap v_slow)
//   - Coupled 2-pole ZDF TPT resonant Sallen-Key low-pass + VCA sharing exact vr::law::lpgResponse equations.
#pragma once

#include "vr/dsp_law.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace vr::dsp {

struct VactrolLpg {
    // Photoresistor cell states (0..1)
    double strikeEnv = 0.0;
    double vFast = 0.0;
    double vSlow = 0.0;
    double conductance = 0.0;

    // 2-pole ZDF TPT SVF state (exact match to vr::law::lpgResponse in small-signal regime)
    double ic1 = 0.0;
    double ic2 = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        strikeEnv = 0.0;
        vFast = 0.0;
        vSlow = 0.0;
        conductance = 0.0;
        ic1 = 0.0;
        ic2 = 0.0;
    }

    void triggerStrike(double strength) noexcept HBA_NONBLOCKING {
        const double s = std::clamp(strength, 0.0, 1.4);
        strikeEnv = std::min(1.35, std::max(strikeEnv, s));
    }

    // Takes on another cell's light, keeping `own` (0..1) of what this one holds.
    void blendCell(const VactrolLpg& other, double own) noexcept HBA_NONBLOCKING {
        strikeEnv = other.strikeEnv + own * (strikeEnv - other.strikeEnv);
        vFast = other.vFast + own * (vFast - other.vFast);
        vSlow = other.vSlow + own * (vSlow - other.vSlow);
        conductance = other.conductance + own * (conductance - other.conductance);
    }

    // Lit at least as brightly as another cell.
    void raiseCell(const VactrolLpg& other) noexcept HBA_NONBLOCKING {
        strikeEnv = std::max(strikeEnv, other.strikeEnv);
        vFast = std::max(vFast, other.vFast);
        vSlow = std::max(vSlow, other.vSlow);
        conductance = std::max(conductance, other.conductance);
    }

    // How long the slow trap takes to let go.
    static double slowSeconds(double lpgDecayMs, double lpgDamp) noexcept HBA_NONBLOCKING {
        const double decaySec = std::clamp(lpgDecayMs, 15.0, 2400.0) * 0.001;
        return std::max(0.055, decaySec * (1.65 + 2.65 * std::clamp(lpgDamp, 0.0, 1.0)));
    }

    // Advance the CdS vactrol ODE by one sample at sample rate `fs`.
    double tickCell(double fs, LpgMode mode, double lpgStrike, double lpgDecayMs, double lpgDamp, double lpgEnvAmt,
                    double modEnv, double ampEnv, double accentBoost) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);

        // Strike impulse decays over ~16 ms (like a 292e trigger pulse into the LED).
        const double strikeDecay = std::exp(-1.0 / (0.016 * safeFs));
        strikeEnv *= strikeDecay;

        // Compute instantaneous LED drive current (0..1).
        const double envCurved = law::waldorfCvCurve(std::clamp(modEnv, 0.0, 1.0));
        double ledTarget = strikeEnv * (0.25 + 0.95 * std::clamp(lpgStrike, 0.0, 1.0)) + accentBoost * 0.45;
        if (mode != LpgMode::ping) {
            ledTarget += lpgEnvAmt * envCurved;
            if (mode == LpgMode::both || mode == LpgMode::vca) {
                ledTarget = std::max(ledTarget, ampEnv * (0.55 + 0.35 * std::clamp(lpgStrike, 0.0, 1.0)));
            }
        }
        ledTarget = std::clamp(ledTarget, 0.0, 1.0);

        // Dual-exponential CdS photoresistor kinetics:
        //   Fast rise (~2.2 ms), fast initial decay + persistent slow trap tail.
        const double decaySec = std::clamp(lpgDecayMs, 15.0, 2400.0) * 0.001;
        const double damp = std::clamp(lpgDamp, 0.0, 1.0);

        const double alphaRiseFast = 1.0 - std::exp(-1.0 / (0.0022 * safeFs));
        const double tauFast = std::max(0.010, decaySec * (0.38 + 0.35 * (1.0 - damp)));
        const double alphaFallFast = 1.0 - std::exp(-1.0 / (tauFast * safeFs));
        if (ledTarget > vFast)
            vFast += alphaRiseFast * (ledTarget - vFast);
        else
            vFast += alphaFallFast * (ledTarget - vFast);

        const double alphaRiseSlow = 1.0 - std::exp(-1.0 / (0.018 * safeFs));
        const double tauSlow = slowSeconds(lpgDecayMs, lpgDamp);
        const double alphaFallSlow = 1.0 - std::exp(-1.0 / (tauSlow * safeFs));
        if (ledTarget > vSlow)
            vSlow += alphaRiseSlow * (ledTarget - vSlow);
        else
            vSlow += alphaFallSlow * (ledTarget - vSlow);

        // Weight of slow trap increases smoothly with Trap Damp.
        const double slowWeight = 0.22 + 0.28 * damp;
        conductance = std::clamp((1.0 - slowWeight) * vFast + slowWeight * vSlow, 0.0, 1.0);
        return conductance;
    }

    // Core 2-pole ZDF TPT resonant low-pass + VCA at arbitrary conductance (used live AND in TruthTests).
    double processAudio(double in, LpgMode mode, double baseCutoffHz, double lpgRes, double gCds, double fs,
                        bool nonlinear = true) noexcept HBA_NONBLOCKING {
        const double vca = law::vactrolVcaGain(mode, baseCutoffHz, gCds);
        if (mode == LpgMode::vca) {
            ic1 = 0.0;
            ic2 = 0.0;
            return in * vca;
        }
        const double safeFs = std::max(fs, 8000.0);
        const double fc = std::clamp(law::vactrolCutoffHz(baseCutoffHz, gCds), 25.0, safeFs * 0.45);
        const double g = std::tan(law::kPi * fc / safeFs);
        const double R = law::lpgDampingR(lpgRes);
        const double k = 2.0 * R;
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;

        const double v3 = in - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;

        // Subtle soft saturation inside resonance state keeps woody LPG bloom organic at hot levels
        // while staying unit-derivative linear at small signal (<= 0.001 dB vs lpgResponse).
        const double next1 = 2.0 * v1 - ic1;
        const double next2 = 2.0 * v2 - ic2;
        if (nonlinear) {
            const double rail = law::stateRail(4.0, safeFs);
            ic1 = rail * std::tanh(next1 / rail);
            ic2 = rail * std::tanh(next2 / rail);
        } else {
            ic1 = next1;
            ic2 = next2;
        }
        if (!std::isfinite(ic1) || !std::isfinite(ic2)) {
            ic1 = 0.0;
            ic2 = 0.0;
            return 0.0;
        }
        return v2 * vca;
    }
};

} // namespace vr::dsp
