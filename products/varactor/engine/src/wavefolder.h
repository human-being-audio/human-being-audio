// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Exact 2nd-Order Antiderivative Antialiased (ADAA2) West Coast Wavefolder + Pre-Tilt + ADAA1 Overdrive + DC Blocker.
#pragma once

#include "vr/dsp_law.h"

#include <hba/dsp/last_value.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace vr::dsp {

struct Adaa2Wavefolder {
    static constexpr double kEps1 = 1.0e-5;
    static constexpr double kEps2 = 1.0e-4;

    double x1 = 0.0;
    double x2 = 0.0;
    double f1_1 = 0.0;
    double f2_1 = 0.0;
    double d1Prev = 0.0;
    bool primed = false;

    // 1-sample dry delay matching ADAA2's exact 1-sample group delay (eliminates dry/wet comb notch).
    double dryPrev = 0.0;

    // ADAA1 cubic overdrive state.
    double odXPrev = 0.0;
    double odF1Prev = 0.0;
    bool odPrimed = false;

    // 1-pole pre-fold tilt filter + post-overdrive 15 Hz DC blocker.
    double tiltLp = 0.0;
    double dcX = 0.0;
    double dcY = 0.0;
    FoldModel lastModel = FoldModel::buchla5;

    struct Poles {
        double tilt = 0.0, dc = 0.0;
    };
    hba::dsp::LastValue<1, Poles> poles{};
    hba::dsp::LastValue<2> restingFold{};

    void reset() noexcept HBA_NONBLOCKING {
        x1 = 0.0;
        x2 = 0.0;
        f1_1 = 0.0;
        f2_1 = 0.0;
        d1Prev = 0.0;
        primed = false;
        dryPrev = 0.0;
        odXPrev = 0.0;
        odF1Prev = 0.0;
        odPrimed = false;
        tiltLp = 0.0;
        dcX = 0.0;
        dcY = 0.0;
    }

    static inline double cubicF0(double u) noexcept HBA_NONBLOCKING {
        const double c = std::clamp(u, -1.0, 1.0);
        return 1.5 * c - 0.5 * c * c * c;
    }

    static inline double cubicF1(double u) noexcept HBA_NONBLOCKING {
        const double a = std::abs(u);
        if (a <= 1.0)
            return 0.75 * u * u - 0.125 * u * u * u * u;
        return a - 0.375;
    }

    double processOverdriveAdaa1(double x, double amount) noexcept HBA_NONBLOCKING {
        const double amt = std::clamp(amount, 0.0, 1.0);
        if (amt <= 1.0e-6) {
            odPrimed = false;
            return x;
        }
        const double drive = 1.0 + amt * 4.5;
        const double u = std::clamp(x * drive, -12.0, 12.0);
        const double f1 = cubicF1(u);
        double wet = 0.0;
        if (!odPrimed) {
            wet = cubicF0(u);
            odPrimed = true;
        } else {
            const double du = u - odXPrev;
            wet = (std::abs(du) < kEps1) ? cubicF0(0.5 * (u + odXPrev)) : (f1 - odF1Prev) / du;
        }
        odXPrev = u;
        odF1Prev = f1;
        const double comp = 1.0 / (1.0 + 0.42 * amt);
        return x * (1.0 - amt) + wet * comp * amt;
    }

    // Core ADAA2 nonlinear fold step matching vr::law::foldTransfer(model, x) with zero aliasing & turning-point
    // safety.
    double processCore(FoldModel model, double x) noexcept HBA_NONBLOCKING {
        const double xSafe = std::isfinite(x) ? x : 0.0;
        const double x0 = std::clamp(xSafe, -12.0, 12.0);
        if (!primed || model != lastModel) {
            lastModel = model;
            x1 = x0;
            x2 = x0;
            const auto at = law::foldAntiderivatives(model, x0);
            f1_1 = at.f1;
            f2_1 = at.f2;
            d1Prev = f1_1;
            primed = true;
            return law::foldTransfer(model, x0);
        }

        const auto at = law::foldAntiderivatives(model, x0);
        const double f1_0 = at.f1;
        const double f2_0 = at.f2;
        const double dx1 = x0 - x1;
        const double d1Curr =
            (std::abs(dx1) < kEps1) ? law::foldAntiderivative1(model, 0.5 * (x0 + x1)) : (f2_0 - f2_1) / dx1;

        const double dx2 = x0 - x2;
        double y = 0.0;
        if (std::abs(dx2) < kEps2) {
            const double xBar = 0.5 * (x0 + x2);
            const double dBar = xBar - x1;
            if (std::abs(dBar) < kEps2) {
                y = law::foldTransfer(model, (x0 + x1 + x2) / 3.0);
            } else {
                const auto bar = law::foldAntiderivatives(model, xBar);
                const double d1Bar = (bar.f2 - f2_1) / dBar;
                y = (2.0 / dBar) * (bar.f1 - d1Bar);
            }
        } else {
            y = 2.0 * (d1Curr - d1Prev) / dx2;
        }

        x2 = x1;
        x1 = x0;
        f1_1 = f1_0;
        f2_1 = f2_0;
        d1Prev = d1Curr;
        return std::isfinite(y) ? y : 0.0;
    }

    // Full voice wavefolder stage: Pre-Tilt -> Drive + Bias -> ADAA2 Fold -> Bias DC Cancel -> Phase-Aligned Mix ->
    // ADAA1 Overdrive -> 15 Hz DC Blocker.
    double process(double inRaw, FoldModel model, double foldAmount, double foldSym, double foldTone, double foldMix,
                   double overdrive, double crossBias, double fs) noexcept HBA_NONBLOCKING {
        const double in = std::isfinite(inRaw) ? inRaw : 0.0;
        const double safeFs = std::max(fs, 8000.0);
        const auto& pole = poles(
            [](double rate) noexcept HBA_NONBLOCKING {
                return Poles{1.0 - std::exp(-2.0 * law::kPi * 700.0 / rate), std::exp(-2.0 * law::kPi * 15.0 / rate)};
            },
            safeFs);
        const double tiltG = pole.tilt;
        tiltLp += tiltG * (in - tiltLp);
        const double hp = in - tiltLp;
        const double tone = std::clamp(foldTone, -1.0, 1.0);
        const double tilted = in + tone * (0.55 * hp - 0.35 * tiltLp);

        const double drive = law::foldDriveGain(foldAmount);
        const double bias = law::foldBiasOffset(foldSym) + crossBias;
        const double foldedRaw = processCore(model, tilted * drive + bias);
        // Cancel static bias offset immediately so note-on with nonzero foldSym never thumps.
        const double biasDc =
            restingFold([](FoldModel fold, double at) noexcept HBA_NONBLOCKING { return law::foldTransfer(fold, at); },
                        model, std::clamp(bias, -12.0, 12.0));
        const double foldedCentred = foldedRaw - biasDc;

        // Mix against 1-sample delayed dry input matching ADAA2's exact 1-sample group delay.
        const double dryAligned = dryPrev;
        dryPrev = in;
        const double mix = std::clamp(foldMix, 0.0, 1.0);
        const double blended = dryAligned * (1.0 - mix) + foldedCentred * mix;
        const double driven = processOverdriveAdaa1(blended, overdrive);

        // Final 15 Hz DC blocker after both wavefolder and overdrive.
        const double dcR = pole.dc;
        const double out = driven - dcX + dcR * dcY;
        dcX = driven;
        dcY = out;
        return std::isfinite(out) ? out : 0.0;
    }
};

} // namespace vr::dsp
