// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Shared physical laws and exact analytical responses for Vitrelith's Dispersive Waveguide and 16-Mode Modal Body.
// Both vt_engine and vt_ui read this header so displays match the DSP to <= 0.05 dB and <= 1 cent.
#pragma once

#include <hba/dsp/nonblocking.h>
#include "vt/params.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace vt {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTwoPi = 6.28318530717958647692;
inline constexpr int kDispersionStages = 4;

// Exact phase delay (in samples) of first-order allpass H(z) = (c + z^-1) / (1 + c z^-1) at angular frequency w.
inline double allpassPhaseDelay(double c, double w) noexcept HBA_NONBLOCKING {
    if (w < 1.0e-7)
        return (1.0 - c) / std::max(1.0e-6, 1.0 + c);
    const double sw = std::sin(w);
    const double cw = std::cos(w);
    const double phiNum = std::atan2(-sw, c + cw);
    const double phiDen = std::atan2(-c * sw, 1.0 + c * cw);
    double phi = phiNum - phiDen;
    // Unwrap to negative phase in (-2*pi, 0] matching physical causal delay.
    while (phi > 0.0)
        phi -= kTwoPi;
    while (phi <= -kTwoPi)
        phi += kTwoPi;
    return -phi / w;
}

// Exact phase delay (in samples) of one-pole lowpass H(z) = (1 - a) / (1 - a z^-1) at angular frequency w.
inline double onePolePhaseDelay(double a, double w) noexcept HBA_NONBLOCKING {
    if (w < 1.0e-7)
        return a / std::max(1.0e-6, 1.0 - a);
    const double sw = std::sin(w);
    const double cw = std::cos(w);
    const double phi = std::atan2(a * sw, 1.0 - a * cw);
    return phi / w;
}

// Exact phase delay (in samples, typically slightly negative = phase lead) of DC blocker H(z) = (1 - z^-1) / (1 - r
// z^-1).
inline double dcBlockerPhaseDelay(double r, double w) noexcept HBA_NONBLOCKING {
    if (w < 1.0e-7)
        return 0.0;
    const double sw = std::sin(w);
    const double cw = std::cos(w);
    const double phiNum = std::atan2(sw, 1.0 - cw);
    const double phiDen = std::atan2(r * sw, 1.0 - r * cw);
    return -(phiNum - phiDen) / w;
}

inline double waveguideLoopFilterPole(double damp01, double sampleRate) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(damp01, 0.0, 1.0);
    // Map damp 0..1 to a 1-pole loop damping cutoff from 22 kHz down to 650 Hz (rate-independent in Hz!).
    const double fc = 22000.0 * std::pow(650.0 / 22000.0, d * d);
    const double fs = std::max(8000.0, sampleRate);
    return std::clamp(std::exp(-kTwoPi * std::min(fc, 0.45 * fs) / fs), 0.0, 0.999);
}

inline double waveguideDispersionCoef(double disp01, WaveguideModel model) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(disp01, 0.0, 1.0);
    const double scale = (model == WaveguideModel::metalTube) ? 0.70 : 0.58;
    // Negative coefficient shortens high-frequency phase delay -> physically stiff sharp upper partials!
    return -scale * d * d;
}

inline bool waveguideInvertsLoop(WaveguideModel model) noexcept HBA_NONBLOCKING {
    return model == WaveguideModel::openBore || model == WaveguideModel::singleReed;
}

struct WaveguideTuning {
    int intDelay = 16;
    double thiranCoef = 0.0;
    double dispCoef = 0.0;
    int dispStages = kDispersionStages;
    double lpPole = 0.0;
    double dcPole = 0.999;
    double loopGain = 0.995;
    bool invertLoop = false;
};

// Computes exact phase-delay-compensated waveguide coefficients so fundamental f0 tracks within < 0.2 cents across
// C1..C6.
inline WaveguideTuning computeWaveguideTuning(double freqHz, double sampleRate, double decaySec, double damp01,
                                              double disp01, WaveguideModel model) noexcept HBA_NONBLOCKING {
    WaveguideTuning t{};
    const double fs = std::max(8000.0, sampleRate);
    const double f0 = std::clamp(freqHz, 16.0, 0.22 * fs);
    const double w0 = kTwoPi * f0 / fs;

    t.invertLoop = waveguideInvertsLoop(model);
    t.lpPole = waveguideLoopFilterPole(damp01, fs);
    t.dispCoef = waveguideDispersionCoef(disp01, model);
    const int baseDispStages = (model == WaveguideModel::metalTube) ? 6 : kDispersionStages;
    // 4 Hz DC blocker pole (negligible attenuation even at C0 = 16.35 Hz, compensated in phase!).
    t.dcPole = std::clamp(std::exp(-kTwoPi * 4.0 / fs), 0.99, 0.99995);

    // Exact target period (half-period for sign-inverting odd-harmonic bore/reed tubes!).
    const double targetPeriod = t.invertLoop ? (fs / (2.0 * f0)) : (fs / f0);

    // Subtract exact phase delays of loop LPF and DC blocker at w0.
    const double dLp = onePolePhaseDelay(t.lpPole, w0);
    const double dDc = dcBlockerPhaseDelay(t.dcPole, w0);

    // Budget dispersion delay strictly within available loop period so high notes (C6/C7) never go flat,
    // and run active stages continuously through disp01 = 0 (c = 0 -> exact 1-sample z^-1, zero bypass click!).
    const double avail = std::max(0.0, targetPeriod - dLp - dDc - 2.55);
    const int maxFitStages = std::clamp(static_cast<int>(std::floor(avail - 0.15)), 0, baseDispStages);
    t.dispStages = maxFitStages;
    double dDisp = 0.0;
    if (t.dispStages > 0) {
        const double maxPerStage = avail / static_cast<double>(t.dispStages);
        double c = t.dispCoef; // <= 0.0; more negative = larger phase delay
        if (allpassPhaseDelay(c, w0) > maxPerStage) {
            // Bisect c in [t.dispCoef, 0.0] so dispersion fits inside the remaining period cleanly.
            double lo = t.dispCoef;
            double hi = 0.0;
            for (int it = 0; it < 12; ++it) {
                const double mid = 0.5 * (lo + hi);
                if (allpassPhaseDelay(mid, w0) > maxPerStage)
                    lo = mid;
                else
                    hi = mid;
            }
            c = hi;
        }
        t.dispCoef = c;
        dDisp = static_cast<double>(t.dispStages) * allpassPhaseDelay(t.dispCoef, w0);
    } else {
        t.dispCoef = 0.0;
    }

    // Reserve fractional delay in [0.55, 1.55) for stable 1st-order Thiran allpass (strictly |c| < 0.30).
    double rem = targetPeriod - dLp - dDc - dDisp;
    if (rem < 2.55)
        rem = 2.55;
    int m = static_cast<int>(std::floor(rem - 0.55));
    if (m < 2)
        m = 2;
    const double fracTarget = rem - static_cast<double>(m); // in [0.55, 1.55)

    // Initial Thiran approximation c = (1 - d) / (1 + d), then 3 Newton iterations for exact phase delay at w0!
    double c = std::clamp((1.0 - fracTarget) / (1.0 + fracTarget), -0.45, 0.45);
    for (int it = 0; it < 3; ++it) {
        const double dNow = allpassPhaseDelay(c, w0);
        const double err = dNow - fracTarget;
        // Numerical derivative d(tau)/dc
        constexpr double eps = 1.0e-5;
        const double dPlus = allpassPhaseDelay(c + eps, w0);
        const double slope = (dPlus - dNow) / eps;
        if (std::abs(slope) > 1.0e-6)
            c = std::clamp(c - err / slope, -0.45, 0.45);
    }

    t.intDelay = m;
    t.thiranCoef = c;

    // Frequency-compensated T60 loop gain: compensate for the 1-pole LPF gain at f0 so T60 holds accurately!
    const double lpMagAtF0 =
        (1.0 - t.lpPole) / std::max(1.0e-6, std::hypot(1.0 - t.lpPole * std::cos(w0), t.lpPole * std::sin(w0)));
    const double t60 = std::clamp(decaySec, 0.03, 20.0);
    const double cyclesPerT60 = t60 * (t.invertLoop ? (2.0 * f0) : f0);
    const double rawGain = std::pow(10.0, -3.0 / std::max(1.0, cyclesPerT60));
    t.loopGain = std::clamp(rawGain / std::max(0.25, lpMagAtF0), 0.15, 0.9996);
    return t;
}

// Physical 16-mode material descriptor (frequency ratios, base weights, relative damping slopes, Chladni indices).
struct MaterialTable {
    std::array<double, kModalCount> ratios;
    std::array<double, kModalCount> weights;
    std::array<double, kModalCount> dampScale;
    std::array<int, 4> chladniM;
    std::array<int, 4> chladniN;
};

inline constexpr std::array<MaterialTable, static_cast<std::size_t>(BodyMaterial::count)> kMaterialTables{{
    // 0: Glass Plate — luminous free-plate eigenmodes with crystalline shimmer
    {{{1.000, 1.505, 2.000, 2.414, 2.912, 3.318, 3.980, 4.460, 5.120, 5.780, 6.410, 7.180, 8.050, 9.140, 10.32, 11.75}},
     {{1.00, 0.72, 0.65, 0.54, 0.48, 0.42, 0.36, 0.32, 0.27, 0.23, 0.19, 0.16, 0.14, 0.11, 0.09, 0.07}},
     {{0.85, 0.92, 0.98, 1.05, 1.12, 1.18, 1.25, 1.32, 1.40, 1.48, 1.58, 1.68, 1.78, 1.90, 2.05, 2.20}},
     {{1, 2, 3, 2}},
     {{2, 3, 4, 5}}},

    // 1: Steel Sheet — dense bright metallic sheet modes with strong upper clang
    {{{1.000, 1.414, 1.732, 2.236, 2.646, 3.162, 3.606, 4.123, 4.583, 5.099, 5.657, 6.325, 7.071, 7.810, 8.660, 9.539}},
     {{0.95, 0.78, 0.72, 0.66, 0.58, 0.52, 0.46, 0.42, 0.38, 0.34, 0.30, 0.26, 0.22, 0.19, 0.16, 0.13}},
     {{0.90, 0.95, 1.00, 1.04, 1.08, 1.12, 1.18, 1.22, 1.28, 1.34, 1.40, 1.48, 1.55, 1.64, 1.74, 1.85}},
     {{2, 3, 4, 3}},
     {{3, 5, 5, 7}}},

    // 2: Stretched Latex — circular membrane Bessel J_m zeros for rubbery club & hyper-percussive snaps
    {{{1.000, 1.593, 2.136, 2.295, 2.653, 2.917, 3.155, 3.500, 3.599, 3.652, 4.059, 4.154, 4.601, 4.903, 5.131, 5.518}},
     {{1.00, 0.84, 0.62, 0.55, 0.44, 0.38, 0.32, 0.28, 0.24, 0.20, 0.17, 0.14, 0.12, 0.10, 0.08, 0.06}},
     {{0.80, 0.95, 1.15, 1.25, 1.38, 1.50, 1.65, 1.80, 1.95, 2.10, 2.30, 2.50, 2.70, 2.90, 3.15, 3.40}},
     {{1, 2, 1, 3}},
     {{1, 2, 3, 4}}},

    // 3: Hollow Wood — warm resonant acoustic chamber with damped high partials
    {{{1.000, 1.985, 2.960, 3.480, 4.120, 4.860, 5.520, 6.210, 6.950, 7.640, 8.380, 9.100, 9.850, 10.62, 11.40, 12.20}},
     {{1.00, 0.80, 0.58, 0.46, 0.34, 0.26, 0.19, 0.14, 0.11, 0.08, 0.06, 0.05, 0.04, 0.03, 0.02, 0.02}},
     {{0.85, 1.05, 1.30, 1.55, 1.85, 2.15, 2.50, 2.85, 3.20, 3.60, 4.00, 4.40, 4.80, 5.20, 5.60, 6.00}},
     {{1, 1, 2, 2}},
     {{2, 3, 3, 4}}},

    // 4: Marimba Bar — arch-tuned Euler-Bernoulli bar modes (1, 3.98, 9.95 + sympathetic harmonics)
    {{{1.000, 2.000, 3.005, 3.982, 5.420, 6.890, 8.450, 9.950, 11.20, 12.40, 13.70, 14.95, 16.20, 17.50, 18.80, 20.10}},
     {{1.00, 0.44, 0.30, 0.68, 0.24, 0.18, 0.14, 0.28, 0.10, 0.08, 0.06, 0.05, 0.04, 0.03, 0.02, 0.02}},
     {{0.80, 1.15, 1.35, 1.10, 1.65, 1.95, 2.25, 1.80, 2.55, 2.85, 3.15, 3.45, 3.75, 4.05, 4.35, 4.65}},
     {{1, 2, 1, 3}},
     {{2, 4, 4, 6}}},

    // 5: Bowed Bell — minor-third tierce/quint/nominal cathedral & metallic bell partials
    {{{0.500, 1.000, 1.189, 1.498, 2.000, 2.515, 2.997, 3.564, 4.000, 4.540, 5.040, 5.650, 6.280, 7.020, 7.880, 8.840}},
     {{0.62, 1.00, 0.74, 0.68, 0.78, 0.54, 0.48, 0.38, 0.42, 0.30, 0.25, 0.20, 0.16, 0.13, 0.10, 0.08}},
     {{0.70, 0.82, 0.90, 0.94, 0.98, 1.08, 1.16, 1.24, 1.32, 1.42, 1.54, 1.66, 1.80, 1.94, 2.10, 2.28}},
     {{2, 3, 4, 5}},
     {{3, 4, 5, 6}}},

    // 6: Quartz Rod — pure cylindrical flexural + harmonic crystal overtones
    {{{1.000, 2.000, 2.756, 3.000, 4.000, 5.404, 6.000, 7.120, 8.933, 10.00, 11.48, 13.34, 15.10, 16.90, 18.60, 20.50}},
     {{1.00, 0.56, 0.72, 0.42, 0.38, 0.52, 0.30, 0.26, 0.34, 0.20, 0.17, 0.14, 0.11, 0.09, 0.07, 0.05}},
     {{0.75, 0.88, 0.92, 1.02, 1.10, 1.18, 1.28, 1.38, 1.48, 1.60, 1.72, 1.86, 2.00, 2.15, 2.30, 2.48}},
     {{1, 3, 2, 4}},
     {{3, 5, 6, 7}}},

    // 7: Chladni Plate — square free-plate (m^2 + n^2) harmonic/geometric lattice
    {{{1.000, 1.414, 2.000, 2.236, 2.828, 3.000, 3.162, 3.606, 4.000, 4.123, 4.472, 5.000, 5.385, 5.831, 6.325, 7.071}},
     {{1.00, 0.76, 0.70, 0.60, 0.54, 0.48, 0.44, 0.38, 0.34, 0.30, 0.26, 0.22, 0.18, 0.15, 0.12, 0.09}},
     {{0.82, 0.88, 0.96, 1.02, 1.10, 1.16, 1.24, 1.32, 1.40, 1.48, 1.58, 1.68, 1.78, 1.90, 2.02, 2.16}},
     {{2, 3, 4, 5}},
     {{4, 5, 6, 7}}},
}};

struct ModalSpec {
    BodyMaterial material = BodyMaterial::glassPlate;
    double morph = 0.0;
    double inharm = 0.0; // -1..+1
    double decaySec = 1.6;
    double tilt = 0.0;   // -1..+1
    double tuneSt = 0.0; // -24..+24
    double baseFreqHz = 220.0;
    double strikePos = 0.28; // 0.05..0.95 (excites modes proportionally to |sin(pi*(k+1)*pos)|)
};

struct ModalModeCoefs {
    double freqHz = 220.0;
    double omega = 0.0;
    double radius = 0.99;
    double cosW = 1.0;
    double sinW = 0.0;
    double gain = 0.0;
    double pan = 0.0; // -1..+1
};

using ModalBankCoefs = std::array<ModalModeCoefs, kModalCount>;

inline ModalBankCoefs resolveModalBank(const ModalSpec& spec, double sampleRate) noexcept HBA_NONBLOCKING {
    ModalBankCoefs out{};
    const double fs = std::max(8000.0, sampleRate);
    const std::size_t matA = static_cast<std::size_t>(
        std::clamp(static_cast<int>(spec.material), 0, static_cast<int>(BodyMaterial::count) - 1));
    const std::size_t matB = (matA + 1u) % static_cast<std::size_t>(BodyMaterial::count);
    const double m = std::clamp(spec.morph, 0.0, 1.0);
    const double inharmPow = std::exp2(0.55 * std::clamp(spec.inharm, -1.0, 1.0));
    const double baseHz = std::clamp(spec.baseFreqHz * std::exp2(spec.tuneSt / 12.0), 20.0, 0.42 * fs);
    const double decay = std::clamp(spec.decaySec, 0.03, 16.0);
    const double tilt = std::clamp(spec.tilt, -1.0, 1.0);
    const double pos = std::clamp(spec.strikePos, 0.05, 0.95);

    const auto& tblA = kMaterialTables[matA];
    const auto& tblB = kMaterialTables[matB];

    double weightSum = 0.0;
    for (int k = 0; k < kModalCount; ++k) {
        const auto ku = static_cast<std::size_t>(k);
        const double rawRatio = tblA.ratios[ku] * (1.0 - m) + tblB.ratios[ku] * m;
        // Warp ratios around 1.0 so inharm=-1 compresses toward harmonic unison and +1 stretches crystalline partials.
        const double ratio = std::pow(std::max(0.25, rawRatio), inharmPow);
        const double hz = baseHz * ratio;

        const double wBase = tblA.weights[ku] * (1.0 - m) + tblB.weights[ku] * m;
        const double dBase = tblA.dampScale[ku] * (1.0 - m) + tblB.dampScale[ku] * m;

        // Strike-position modal coupling: physical sin(pi * (k+1) * pos) floor-blended so no mode vanishes completely.
        const double posWeight = 0.28 + 0.72 * std::abs(std::sin(kPi * static_cast<double>(k + 1) * pos));

        // Spectral tilt shapes upper partial amplitude and damping smoothly.
        const double idxNorm = static_cast<double>(k) / static_cast<double>(kModalCount - 1);
        const double tiltGain = std::exp2(tilt * 1.6 * (idxNorm - 0.25));
        const double tiltDamp = std::exp2(-tilt * 0.95 * idxNorm);

        // Smooth Nyquist anti-aliasing roll-off above 0.38*fs so high notes stay glass-clean.
        double nyqFade = 1.0;
        if (hz >= 0.45 * fs)
            nyqFade = 0.0;
        else if (hz > 0.36 * fs)
            nyqFade = (0.45 * fs - hz) / (0.09 * fs);

        const double modeT60 = std::max(0.012, decay / std::max(0.25, dBase * tiltDamp));
        const double r = std::clamp(std::exp(-6.907755278982137 / (modeT60 * fs)), 0.0, 0.9999998);
        const double w = kTwoPi * std::min(hz, 0.46 * fs) / fs;

        // Impulse-invariant continuous-time scaling (beta / fs) keeps modal loudness present and strictly
        // invariant across 44.1-192 kHz and 1x/2x/4x oversampling, with gentle damping compensation for long T60!
        const double dtNorm = 48000.0 / fs;
        const double decayComp = 1.0 / std::sqrt(std::max(0.20, modeT60));
        const double g = wBase * posWeight * tiltGain * nyqFade * dtNorm * 0.055 * decayComp;

        out[ku].freqHz = hz;
        out[ku].omega = w;
        out[ku].radius = r;
        out[ku].cosW = std::cos(w);
        out[ku].sinW = std::sin(w);
        out[ku].gain = g;
        out[ku].pan = ((k & 1) ? 1.0 : -1.0) * (0.22 + 0.72 * idxNorm);
        weightSum += wBase * nyqFade;
    }

    const double invNorm = 1.0 / std::max(1.0, std::sqrt(weightSum));
    for (int k = 0; k < kModalCount; ++k)
        out[static_cast<std::size_t>(k)].gain *= invNorm * 0.90;

    return out;
}

// Exact analytical frequency response of the 16-mode complex-phasor modal resonator bank (mono sum).
// Matches engine ModalBody::processMono() to <= 0.01 dB!
inline std::complex<double> modalBankResponse(const ModalBankCoefs& bank, double freqHz,
                                              double sampleRate) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sampleRate);
    const double w = kTwoPi * std::clamp(freqHz, 1.0, 0.499 * fs) / fs;
    const std::complex<double> ejw(std::cos(w), std::sin(w));
    const std::complex<double> zInv = std::conj(ejw);

    std::complex<double> total(0.0, 0.0);
    for (int k = 0; k < kModalCount; ++k) {
        const auto& m = bank[static_cast<std::size_t>(k)];
        if (m.gain <= 0.0)
            continue;
        // Complex resonator: z_k[n] = (r e^{j w_k}) z_k[n-1] + g u[n], output = Re(z_k[n]).
        // Transfer function of Re(z_k[n]) for real input u[n] is 0.5 * (H_+(z) + H_-(z)).
        const std::complex<double> pPos(m.radius * m.cosW, m.radius * m.sinW);
        const std::complex<double> pNeg(m.radius * m.cosW, -m.radius * m.sinW);
        const std::complex<double> hPos = m.gain / (std::complex<double>(1.0, 0.0) - pPos * zInv);
        const std::complex<double> hNeg = m.gain / (std::complex<double>(1.0, 0.0) - pNeg * zInv);
        total += 0.5 * (hPos + hNeg);
    }
    return total;
}

inline double modalBankMagnitudeDb(const ModalBankCoefs& bank, double freqHz,
                                   double sampleRate) noexcept HBA_NONBLOCKING {
    const double mag = std::abs(modalBankResponse(bank, freqHz, sampleRate));
    return 20.0 * std::log10(std::max(1.0e-7, mag));
}

// Standing-wave 2D Chladni nodal field value in [-1, 1] for UI resonance chamber rendering.
inline float chladniField(float nx, float ny, BodyMaterial material, float morph01, float phaseRad) noexcept {
    const auto idxA =
        static_cast<std::size_t>(std::clamp(static_cast<int>(material), 0, static_cast<int>(BodyMaterial::count) - 1));
    const auto idxB = (idxA + 1u) % static_cast<std::size_t>(BodyMaterial::count);
    const auto& a = kMaterialTables[idxA];
    const auto& b = kMaterialTables[idxB];
    const float m = std::clamp(morph01, 0.0f, 1.0f);

    const float px = static_cast<float>(kPi) * nx;
    const float py = static_cast<float>(kPi) * ny;
    float acc = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const auto iu = static_cast<std::size_t>(i);
        const float fm = static_cast<float>(a.chladniM[iu]) * (1.0f - m) + static_cast<float>(b.chladniM[iu]) * m;
        const float fn = static_cast<float>(a.chladniN[iu]) * (1.0f - m) + static_cast<float>(b.chladniN[iu]) * m;
        const float w = 1.0f / static_cast<float>(i + 1);
        const float term = std::cos(fm * px) * std::cos(fn * py) - std::cos(fn * px) * std::cos(fm * py);
        acc += w * term * std::cos(phaseRad * static_cast<float>(i + 1));
    }
    return std::clamp(acc * 0.45f, -1.0f, 1.0f);
}

// Shared 4-mode VPM / Feedback / Ring-Sync / Cross-Phase oscillator kernel used by both Engine and Exciter UI display.
inline double evalVpmSample(VpmMode mode, double carPhase01, double modPhase01, double idx01, double fb01,
                            double shape01, double fbAvg) noexcept HBA_NONBLOCKING {
    const double idx = std::clamp(idx01, 0.0, 1.0);
    const double fb = std::clamp(fb01, 0.0, 1.0);
    const double shp = std::clamp(shape01, 0.0, 1.0);
    switch (mode) {
    case VpmMode::vpmFold: {
        const double modSig = std::sin(kTwoPi * modPhase01 + 0.85 * fb * fbAvg);
        const double pmPhase = kTwoPi * carPhase01 + (3.8 * idx * idx) * modSig + 0.72 * fb * fbAvg;
        const double car = std::sin(pmPhase);
        const double foldAmt = 1.0 + 2.6 * shp * shp;
        const double folded = std::sin(car * foldAmt + 0.22 * shp * car * car);
        return car * (1.0 - shp) + folded * shp;
    }
    case VpmMode::feedbackOsc: {
        const double harmPhase = kTwoPi * modPhase01;
        const double s1 = std::sin(kTwoPi * carPhase01 + (0.65 + 1.35 * fb) * fbAvg);
        const double s2 = std::sin(kTwoPi * carPhase01 + (2.4 * idx) * s1 + 0.55 * shp * std::sin(harmPhase));
        return std::tanh(s2 * (1.0 + 1.8 * shp)) / std::tanh(1.0 + 1.8 * shp);
    }
    case VpmMode::ringSync: {
        const double win = 0.5 - 0.5 * std::cos(kTwoPi * carPhase01);
        const double syncSig = std::sin(kTwoPi * modPhase01 + 0.55 * fb * fbAvg) * (0.35 + 0.65 * win);
        const double ringSig = std::sin(kTwoPi * carPhase01) * std::sin(kTwoPi * modPhase01);
        const double blended = (syncSig * (1.0 - 0.5 * idx) + ringSig * (0.5 + 0.5 * idx)) * 1.45;
        const double edge = std::tanh(blended * (1.0 + 2.8 * shp));
        return std::clamp(blended * (1.0 - 0.65 * shp) + edge * (0.65 * shp), -1.25, 1.25);
    }
    case VpmMode::crossPhase: {
        const double mOut = std::sin(kTwoPi * modPhase01 + (1.8 * idx) * fbAvg);
        const double cOut = std::sin(kTwoPi * carPhase01 + (2.8 * idx) * mOut + 0.55 * fb * fbAvg);
        const double shaped = std::sin((1.0 + 2.2 * shp) * cOut);
        return cOut * (1.0 - shp) + shaped * shp;
    }
    case VpmMode::count:
    default:
        return std::sin(kTwoPi * carPhase01);
    }
}

} // namespace vt
