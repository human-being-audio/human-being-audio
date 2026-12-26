// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Shared analytical DSP truth laws for Varactor:
//   - Five exact ADAA2 wavefolder laws (F0, F1, F2)
//   - Nord Modular auto-compensated cubic overdrive
//   - Waldorf Pulse Plus & Novation SBS ROM CV curves
//   - Nonlinear CdS Vactrol 292e LPG cutoff, VCA, and 2-pole frequency response
//   - Five ZDF Diode-Acid & Nord filter topologies with exact small-signal H(z)
// Used identically by Engine, GPU UI displays, and TruthTests (<= 0.05 dB vs probe).
#pragma once

#include "vr/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace vr::law {

inline constexpr double kPi = std::numbers::pi_v<double>;

// -----------------------------------------------------------------------------
// Hardware-derived CV curves (Waldorf Pulse Plus @ 0x2e10, Novation SBS @ 0x8d14)
// -----------------------------------------------------------------------------

// Waldorf concave exponential CV response (gamma = 0.483, midpoint 0.7154).
inline double waldorfCvCurve(double x) noexcept HBA_NONBLOCKING {
    const double u = std::clamp(x, 0.0, 1.0);
    return std::pow(u, 0.483);
}

// Novation Super Bass Station acid envelope CV curve (midpoint 0.516).
inline double acidCvCurve(double x) noexcept HBA_NONBLOCKING {
    const double u = std::clamp(x, 0.0, 1.0);
    return 0.46 * u + 0.54 * u * u;
}

// -----------------------------------------------------------------------------
// Nord Modular v3.03 Auto-Compensated Cubic Overdrive
// -----------------------------------------------------------------------------

inline double nordOverdrive(double x, double amount) noexcept HBA_NONBLOCKING {
    const double amt = std::clamp(amount, 0.0, 1.0);
    if (amt <= 1e-6)
        return x;
    const double drive = 1.0 + amt * 4.5;
    const double u = std::clamp(x * drive, -1.0, 1.0);
    const double wet = 1.5 * u - 0.5 * u * u * u;
    // RMS-compensated mix so sweeping Overdrive stays punchy without blowing headroom.
    const double comp = 1.0 / (1.0 + 0.42 * amt);
    return x * (1.0 - amt) + wet * comp * amt;
}

// -----------------------------------------------------------------------------
// Exact ADAA2 Wavefolder Antiderivatives (F0, F1, F2)
// -----------------------------------------------------------------------------

namespace detail {

struct CellVal {
    double f0 = 0.0;
    double f1 = 0.0;
    double f2 = 0.0;
};

// Symmetric breakpoint cell: slope 0 for |x| <= b, slope +1 outside.
inline CellVal symCell(double x, double b) noexcept HBA_NONBLOCKING {
    if (x > b) {
        const double d = x - b;
        return {d, 0.5 * d * d, (1.0 / 6.0) * d * d * d};
    }
    if (x < -b) {
        const double d = x + b;
        return {d, 0.5 * d * d, (1.0 / 6.0) * d * d * d};
    }
    return {0.0, 0.0, 0.0};
}

// One-sided positive breakpoint cell (x > b).
inline CellVal posCell(double x, double b) noexcept HBA_NONBLOCKING {
    if (x > b) {
        const double d = x - b;
        return {d, 0.5 * d * d, (1.0 / 6.0) * d * d * d};
    }
    return {0.0, 0.0, 0.0};
}

// One-sided negative breakpoint cell (x < -b).
inline CellVal negCell(double x, double b) noexcept HBA_NONBLOCKING {
    if (x < -b) {
        const double d = x + b;
        return {d, 0.5 * d * d, (1.0 / 6.0) * d * d * d};
    }
    return {0.0, 0.0, 0.0};
}

inline CellVal addScaled(CellVal acc, CellVal c, double w) noexcept HBA_NONBLOCKING {
    acc.f0 += w * c.f0;
    acc.f1 += w * c.f1;
    acc.f2 += w * c.f2;
    return acc;
}

inline CellVal evalBuchla5Raw(double x) noexcept HBA_NONBLOCKING {
    CellVal acc{x, 0.5 * x * x, (1.0 / 6.0) * x * x * x};
    acc = addScaled(acc, symCell(x, 0.42), -2.4);
    acc = addScaled(acc, symCell(x, 1.05), +2.8);
    acc = addScaled(acc, symCell(x, 1.78), -2.8);
    acc = addScaled(acc, symCell(x, 2.55), +2.6);
    acc = addScaled(acc, symCell(x, 3.35), -2.2);
    acc = addScaled(acc, symCell(x, 4.20), +1.0);
    constexpr double kGain = 1.45;
    return {acc.f0 * kGain, acc.f1 * kGain, acc.f2 * kGain};
}

inline CellVal evalBuchla5(double x) noexcept HBA_NONBLOCKING {
    // Direct outer-rail quadratic for |x| > 4.20 eliminates canceling x^3/6 precision loss in ADAA2.
    constexpr double kRail = 4.20;
    if (x > kRail) {
        const CellVal edge = evalBuchla5Raw(kRail);
        const double d = x - kRail;
        return {edge.f0, edge.f1 + edge.f0 * d, edge.f2 + edge.f1 * d + 0.5 * edge.f0 * d * d};
    }
    if (x < -kRail) {
        const CellVal edge = evalBuchla5Raw(kRail);
        const double d = (-x) - kRail;
        const double f0 = edge.f0;
        const double f1 = edge.f1 + f0 * d;
        const double f2 = edge.f2 + edge.f1 * d + 0.5 * f0 * d * d;
        return {-f0, f1, -f2};
    }
    return evalBuchla5Raw(x);
}

inline CellVal evalSineFold(double x) noexcept HBA_NONBLOCKING {
    const double s = std::sin(x);
    const double c = std::cos(x);
    return {s, -c, -s};
}

inline CellVal evalWaveWrap(double x) noexcept HBA_NONBLOCKING {
    // Exact periodic triangle wavefolder (period 4) with zero-mean F1 and periodic F2.
    const double q = std::floor(x * 0.25);
    const double r = x - 4.0 * q;
    if (r < 1.0) {
        return {r, 0.5 * r * r - 0.5, (1.0 / 6.0) * r * r * r - 0.5 * r};
    }
    if (r < 3.0) {
        const double u = r - 2.0;
        return {-u, -0.5 * u * u + 0.5, -(1.0 / 6.0) * u * u * u + 0.5 * u};
    }
    const double u = r - 4.0;
    return {u, 0.5 * u * u - 0.5, (1.0 / 6.0) * u * u * u - 0.5 * u};
}

inline CellVal evalAsymPinchRaw(double x) noexcept HBA_NONBLOCKING {
    CellVal acc{x, 0.5 * x * x, (1.0 / 6.0) * x * x * x};
    acc = addScaled(acc, posCell(x, 0.32), -2.6);
    acc = addScaled(acc, posCell(x, 0.86), +3.1);
    acc = addScaled(acc, posCell(x, 1.52), -2.9);
    acc = addScaled(acc, posCell(x, 2.26), +2.6);
    acc = addScaled(acc, posCell(x, 3.15), -1.2);
    acc = addScaled(acc, negCell(x, 0.55), -2.1);
    acc = addScaled(acc, negCell(x, 1.38), +2.3);
    acc = addScaled(acc, negCell(x, 2.30), -2.2);
    acc = addScaled(acc, negCell(x, 3.35), +1.0);
    constexpr double kGain = 1.45;
    return {acc.f0 * kGain, acc.f1 * kGain, acc.f2 * kGain};
}

inline CellVal evalAsymPinch(double x) noexcept HBA_NONBLOCKING {
    // Direct outer-rail quadratics beyond positive/negative clamp breakpoints prevent x^3 cancellation.
    constexpr double kPosRail = 3.15;
    constexpr double kNegRail = -3.35;
    if (x > kPosRail) {
        const CellVal edge = evalAsymPinchRaw(kPosRail);
        const double d = x - kPosRail;
        return {edge.f0, edge.f1 + edge.f0 * d, edge.f2 + edge.f1 * d + 0.5 * edge.f0 * d * d};
    }
    if (x < kNegRail) {
        const CellVal edge = evalAsymPinchRaw(kNegRail);
        const double d = x - kNegRail;
        return {edge.f0, edge.f1 + edge.f0 * d, edge.f2 + edge.f1 * d + 0.5 * edge.f0 * d * d};
    }
    return evalAsymPinchRaw(x);
}

inline CellVal evalChebyshev(double x) noexcept HBA_NONBLOCKING {
    // Weighted multi-harmonic trigonometric fold series (1st, 2nd, 3rd, 5th).
    const double s1 = std::sin(x), c1 = std::cos(x);
    const double s2 = std::sin(2.0 * x), c2 = std::cos(2.0 * x);
    const double s3 = std::sin(3.0 * x), c3 = std::cos(3.0 * x);
    const double s5 = std::sin(5.0 * x), c5 = std::cos(5.0 * x);
    const double f0 = 0.62 * s1 + 0.24 * s2 + 0.30 * s3 - 0.16 * s5;
    const double f1 = -0.62 * c1 - 0.12 * c2 - 0.10 * c3 + (0.16 / 5.0) * c5;
    const double f2 = -0.62 * s1 - 0.06 * s2 - (0.10 / 3.0) * s3 + (0.16 / 25.0) * s5;
    return {f0, f1, f2};
}

} // namespace detail

// Maps normalized Fold Depth (0..1) into input drive gain (1.0 .. 9.5).
inline double foldDriveGain(double foldAmount) noexcept HBA_NONBLOCKING {
    const double a = std::clamp(foldAmount, 0.0, 1.0);
    return 1.0 + 8.5 * a * (0.45 + 0.55 * a);
}

inline double foldBiasOffset(double foldSym) noexcept HBA_NONBLOCKING { return std::clamp(foldSym, -1.0, 1.0) * 1.15; }

inline double foldTransfer(FoldModel model, double x) noexcept HBA_NONBLOCKING {
    switch (model) {
    case FoldModel::buchla5:
        return detail::evalBuchla5(x).f0;
    case FoldModel::sineFold:
        return detail::evalSineFold(x).f0;
    case FoldModel::waveWrap:
        return detail::evalWaveWrap(x).f0;
    case FoldModel::asymPinch:
        return detail::evalAsymPinch(x).f0;
    case FoldModel::chebyshev:
        return detail::evalChebyshev(x).f0;
    case FoldModel::count:
        break;
    }
    return detail::evalBuchla5(x).f0;
}

// The wavefolder stage's level transfer, as a voice plays it: Fold Depth and Fold Bias into the model, the offset the
// bias leaves taken off, Fold Mix against the dry signal, then Overdrive.
inline double foldStageTransfer(FoldModel model, double x, double foldAmount, double foldSym, double foldMix,
                                double overdrive) noexcept HBA_NONBLOCKING {
    const double bias = foldBiasOffset(foldSym);
    const double folded =
        foldTransfer(model, std::clamp(x * foldDriveGain(foldAmount) + bias, -12.0, 12.0)) - foldTransfer(model, bias);
    const double mix = std::clamp(foldMix, 0.0, 1.0);
    return nordOverdrive(x * (1.0 - mix) + folded * mix, overdrive);
}

inline double foldAntiderivative1(FoldModel model, double x) noexcept HBA_NONBLOCKING {
    switch (model) {
    case FoldModel::buchla5:
        return detail::evalBuchla5(x).f1;
    case FoldModel::sineFold:
        return detail::evalSineFold(x).f1;
    case FoldModel::waveWrap:
        return detail::evalWaveWrap(x).f1;
    case FoldModel::asymPinch:
        return detail::evalAsymPinch(x).f1;
    case FoldModel::chebyshev:
        return detail::evalChebyshev(x).f1;
    case FoldModel::count:
        break;
    }
    return detail::evalBuchla5(x).f1;
}

inline double foldAntiderivative2(FoldModel model, double x) noexcept HBA_NONBLOCKING {
    switch (model) {
    case FoldModel::buchla5:
        return detail::evalBuchla5(x).f2;
    case FoldModel::sineFold:
        return detail::evalSineFold(x).f2;
    case FoldModel::waveWrap:
        return detail::evalWaveWrap(x).f2;
    case FoldModel::asymPinch:
        return detail::evalAsymPinch(x).f2;
    case FoldModel::chebyshev:
        return detail::evalChebyshev(x).f2;
    case FoldModel::count:
        break;
    }
    return detail::evalBuchla5(x).f2;
}

// Both antiderivatives at one place, which the piecewise folds work out together. The trigonometric folds are left to
// two calls: a sine and a cosine taken together can round differently from each alone.
struct FoldAntiderivatives {
    double f1 = 0.0, f2 = 0.0;
};
inline FoldAntiderivatives foldAntiderivatives(FoldModel model, double x) noexcept HBA_NONBLOCKING {
    if (model == FoldModel::sineFold || model == FoldModel::chebyshev) {
        const double f1 = foldAntiderivative1(model, x);
        return {f1, foldAntiderivative2(model, x)};
    }
    const auto cell = model == FoldModel::waveWrap    ? detail::evalWaveWrap(x)
                      : model == FoldModel::asymPinch ? detail::evalAsymPinch(x)
                                                      : detail::evalBuchla5(x);
    return {cell.f1, cell.f2};
}

// -----------------------------------------------------------------------------
// Nonlinear CdS Vactrol 292e Low-Pass Gate Law
// -----------------------------------------------------------------------------

inline double vactrolCutoffHz(double baseCutoffHz, double conductance) noexcept HBA_NONBLOCKING {
    const double base = std::clamp(baseCutoffHz, 30.0, 20000.0);
    const double g = std::clamp(conductance, 0.0, 1.0);
    const double baseNorm = std::log(base / 30.0) / std::log(20000.0 / 30.0);
    // Authentic CdS photoresistor sweep: blooms musically (~3.5-4.5 octaves above base at full strike)
    // instead of slamming flat into 20 kHz, preserving warm woody 292e resonance throughout the decay!
    const double curved = std::pow(g, 0.85);
    const double norm = std::clamp(baseNorm + (1.0 - baseNorm) * (0.68 * curved), 0.0, 1.0);
    return 30.0 * std::pow(20000.0 / 30.0, norm);
}

inline double vactrolVcaGain(LpgMode mode, double baseCutoffHz, double conductance) noexcept HBA_NONBLOCKING {
    if (mode == LpgMode::lp)
        return 1.0;
    const double base = std::clamp(baseCutoffHz, 30.0, 20000.0);
    const double g = std::clamp(conductance, 0.0, 1.0);
    const double baseNorm = std::log(base / 30.0) / std::log(20000.0 / 30.0);
    if (mode == LpgMode::vca)
        return std::clamp(0.08 * baseNorm + 0.92 * std::pow(g, 0.80), 0.0, 1.0);
    return std::clamp(0.12 * baseNorm + 0.88 * std::pow(g, 0.68), 0.0, 1.0);
}

inline double lpgDampingR(double lpgRes) noexcept HBA_NONBLOCKING {
    return std::clamp(0.78 - 0.68 * std::clamp(lpgRes, 0.0, 1.0), 0.08, 0.95);
}

// Exact steady-state complex frequency response of the 2-pole TPT LPG at fixed conductance.
inline std::complex<double> lpgResponse(LpgMode mode, double baseCutoffHz, double lpgRes, double conductance,
                                        double freqHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double vca = vactrolVcaGain(mode, baseCutoffHz, conductance);
    if (mode == LpgMode::vca)
        return {vca, 0.0};
    const double fs = std::max(sampleRate, 8000.0);
    const double fc = std::clamp(vactrolCutoffHz(baseCutoffHz, conductance), 25.0, fs * 0.45);
    const double g = std::tan(kPi * fc / fs);
    const double R = lpgDampingR(lpgRes);
    const double T = std::tan(kPi * std::clamp(freqHz, 0.0, fs * 0.499) / fs);
    const std::complex<double> denom(g * g - T * T, 2.0 * R * g * T);
    return (vca * g * g) / denom;
}

// -----------------------------------------------------------------------------
// Diode-Acid 18, Nord 24, Liquid 12, Acid BP & Notch Morph Exact ZDF Laws
// -----------------------------------------------------------------------------

inline double acidClampCutoff(double cutoffHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return std::clamp(cutoffHz, 20.0, std::max(sampleRate, 8000.0) * 0.44);
}

inline double acidPoleG(double cutoffHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double fs = std::max(sampleRate, 8000.0);
    return std::tan(kPi * acidClampCutoff(cutoffHz, fs) / fs);
}

// The ceiling of a saturator that a filter's state passes through every sample. It takes about s^3 / (3 L^2) off the
// state each time, so L follows the square root of the rate for the loss, which is damping, to be the same a second.
// `atPresetRate` is the ceiling at 48 kHz and 2x, where the factory presets are voiced.
inline double stateRail(double atPresetRate, double sampleRate) noexcept HBA_NONBLOCKING {
    return atPresetRate * std::sqrt(sampleRate / 96000.0);
}

inline double acidFirstPoleG(double g) noexcept HBA_NONBLOCKING { return 0.55 * g; }

inline double acidFeedbackHpG(double sampleRate) noexcept HBA_NONBLOCKING {
    const double fs = std::max(sampleRate, 8000.0);
    return std::tan(kPi * 95.0 / fs);
}

inline double acidFeedbackK(AcidModel model, double res) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res, 0.0, 1.0);
    switch (model) {
    case AcidModel::acid18:
        return 4.18 * r;
    case AcidModel::nord24:
        return 3.88 * r;
    case AcidModel::acidBp:
        return 3.55 * r;
    default:
        return 0.0;
    }
}

inline double acidPassbandComp(AcidModel model, double res) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res, 0.0, 1.0);
    switch (model) {
    case AcidModel::acid18:
        return 1.0 + 0.38 * acidFeedbackK(model, r); // Preserves punchy acid bass weight under high squelch
    case AcidModel::nord24:
        return 1.0 + 0.65 * acidFeedbackK(model, r); // Bass-compensated 24 dB ladder preservation
    default:
        return 1.0;
    }
}

inline double liquidSvfR(AcidModel model, double res) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res, 0.0, 1.0);
    if (model == AcidModel::notchMorph)
        return std::clamp(0.85 - 0.77 * r, 0.07, 0.95);
    return std::clamp(0.95 - 0.89 * r, 0.055, 0.98);
}

// Exact small-signal discrete complex frequency response H(e^{j*w}) matching live AcidFilter <= 0.01 dB.
inline std::complex<double> acidResponse(AcidModel model, double cutoffHz, double res, double freqHz,
                                         double sampleRate) noexcept HBA_NONBLOCKING {
    if (model == AcidModel::bypass)
        return {1.0, 0.0};
    const double fs = std::max(sampleRate, 8000.0);
    const double f = std::clamp(freqHz, 0.0, fs * 0.499);
    const double g = acidPoleG(cutoffHz, fs);
    const double T = std::tan(kPi * f / fs);
    const std::complex<double> jT(0.0, T);

    switch (model) {
    case AcidModel::acid18: {
        const double g1 = acidFirstPoleG(g);
        const double gHp = acidFeedbackHpG(fs);
        const double k = acidFeedbackK(model, res);
        const double comp = acidPassbandComp(model, res);
        const auto p1 = g1 / (g1 + jT);
        const auto p = g / (g + jT);
        const auto fwd = p1 * p * p * p;
        const auto hFb = jT / (gHp + jT);
        return (comp * fwd) / (1.0 + k * hFb * fwd);
    }
    case AcidModel::nord24: {
        const double k = acidFeedbackK(model, res);
        const double comp = acidPassbandComp(model, res);
        const auto p = g / (g + jT);
        const auto p4 = p * p * p * p;
        return (comp * p4) / (1.0 + k * p4);
    }
    case AcidModel::liquid12: {
        const double R = liquidSvfR(model, res);
        const std::complex<double> denom(g * g - T * T, 2.0 * R * g * T);
        return (g * g) / denom;
    }
    case AcidModel::acidBp: {
        // Warm, punchy 12/24 dB hybrid ladder bandpass (p - p^3) retains rich low-mid body instead of thin 9 kHz
        // shriek.
        const double k = acidFeedbackK(model, res);
        const auto p = g / (g + jT);
        const auto p2 = p * p;
        const auto p3 = p2 * p;
        const auto p4 = p2 * p2;
        return (1.65 * (p - p3)) / (1.0 + k * p4);
    }
    case AcidModel::notchMorph: {
        const double R = liquidSvfR(model, res);
        const double r = std::clamp(res, 0.0, 1.0);
        const std::complex<double> denom(g * g - T * T, 2.0 * R * g * T);
        const std::complex<double> num(g * g - T * T, 0.35 * r * g * T);
        return num / denom;
    }
    case AcidModel::bypass:
    case AcidModel::count:
        break;
    }
    return {1.0, 0.0};
}

// Combined circuit response (for visual overlay and end-to-end verification).
inline std::complex<double> circuitResponse(CircuitRoute route, LpgMode lpgMode, double lpgCutoffHz, double lpgRes,
                                            double vactrolG, AcidModel acidModel, double acidCutoffHz, double acidRes,
                                            double acidMix, double freqHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const auto hLpg = lpgResponse(lpgMode, lpgCutoffHz, lpgRes, vactrolG, freqHz, sampleRate);
    const auto hAcidDry = acidResponse(acidModel, acidCutoffHz, acidRes, freqHz, sampleRate);
    const double mix = std::clamp(acidMix, 0.0, 1.0);
    const auto hAcid = (1.0 - mix) + mix * hAcidDry;
    switch (route) {
    case CircuitRoute::lpgToAcid:
    case CircuitRoute::acidToLpg:
        return hLpg * hAcid;
    case CircuitRoute::parallel:
        return 0.5 * (hLpg + hAcid);
    case CircuitRoute::splitSub:
        return hLpg * hAcid;
    case CircuitRoute::count:
        break;
    }
    return hLpg * hAcid;
}

} // namespace vr::law
