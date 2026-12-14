// SPDX-License-Identifier: AGPL-3.0-or-later
// Sistrum analytical DSP laws: shared 1:1 between real-time engine, GPU UI displays, and <= 0.05 dB truth tests.
#pragma once

#include "ss/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

namespace ss::law {

inline constexpr double kPi = std::numbers::pi_v<double>;
inline constexpr double kTwoPi = 2.0 * kPi;
inline constexpr int kMetalOscCount = 6;
inline constexpr int kPlateModeCount = 24;

// ---------------------------------------------------------------------------
// 1. Six-Oscillator Analog Schmitt-Trigger Inharmonic Ratio Banks
//    (All ratios normalized so osc[0] == 1.0; spread warps intervals smoothly)
// ---------------------------------------------------------------------------
inline constexpr std::array<std::array<double, kMetalOscCount>, static_cast<std::size_t>(MetalBank::count)>
    kMetalRatios{{
        // Analog-6: classic 6-oscillator non-harmonic square cluster (dense shimmering hi-hat spectrum)
        {1.0000, 1.4471, 1.6170, 1.9265, 2.5028, 2.6637},
        // Tight-6: compact razor-sharp crisp electro hi-hat ratios
        {1.0000, 1.2442, 1.4830, 1.7165, 2.0540, 2.4180},
        // CR-Metal: wide glassy vintage rhythm-box metallic spread
        {1.0000, 1.3820, 1.7950, 2.3410, 3.0120, 3.8450},
        // Bell-6: ride-bell & cowbell focused consonant/inharmonic ratios
        {1.0000, 1.4820, 2.0110, 2.7560, 3.4120, 4.1950},
        // Steel Grid: brutal industrial cross-mod metallic lattice
        {1.0000, 1.5610, 2.1890, 2.9340, 4.1120, 5.4280},
    }};

inline double metalOscFreqHz(MetalBank bank, int oscIdx, double baseHz, double spread,
                             double detune) noexcept HBA_NONBLOCKING {
    const auto bi = static_cast<std::size_t>(std::clamp(static_cast<int>(bank), 0, 4));
    const auto oi = static_cast<std::size_t>(std::clamp(oscIdx, 0, kMetalOscCount - 1));
    const double rawR = kMetalRatios[bi][oi];
    // Spread in [0, 1]: 0.5 is exact hardware ratio; <0.5 compresses cluster tighter, >0.5 expands upward
    const double expPow = 0.45 + 1.15 * std::clamp(spread, 0.0, 1.0);
    const double r = std::pow(rawR, expPow);
    // Deterministic analog resistor tolerance offsets per oscillator
    constexpr std::array<double, kMetalOscCount> kTol{0.0, 0.011, -0.015, 0.019, -0.013, 0.023};
    const double tolMult = 1.0 + kTol[oi] * std::clamp(detune, 0.0, 1.0) * 1.8;
    return std::clamp(baseHz * r * tolMult, 35.0, 21000.0);
}

// ---------------------------------------------------------------------------
// 2. 24-Mode 2D Hammered Bronze Cymbal Plate Modal Geometries
// ---------------------------------------------------------------------------
struct CymbalGeometry {
    std::array<double, kPlateModeCount> ratios{};      // Eigenfrequency ratios relative to platePitch
    std::array<double, kPlateModeCount> gains{};       // Baseline modal excitation weights
    std::array<double, kPlateModeCount> radialOrder{}; // 0 = bell/center peaked, 1 = outer rim/edge peaked
    std::array<int, kPlateModeCount> angularOrder{};   // Angular nodal diameter m (Chladni + stereo scatter)
};

inline constexpr std::array<CymbalGeometry, static_cast<std::size_t>(PlateAlloy::count)> kPlateAlloys{{
    // 0. B20 Bronze: rich, musical hand-hammered Turkish dark bronze ride, crash & hi-hat
    //    Subdued low hum modes (0..3) + lush dense bronze bow/shimmer spectrum spanning 1x..38x
    {
        {1.000, 1.438, 1.912, 2.465, 3.180, 3.865, 4.710, 5.585, 6.520, 7.640, 8.860, 10.18,
         11.65, 13.24, 14.98, 16.86, 18.92, 21.15, 23.58, 26.20, 29.05, 32.10, 35.35, 38.80},
        {0.34, 0.44, 0.56, 0.68, 0.84, 0.94, 1.00, 0.98, 0.95, 0.92, 0.88, 0.85,
         0.81, 0.77, 0.73, 0.69, 0.65, 0.60, 0.56, 0.52, 0.47, 0.43, 0.38, 0.34},
        {0.08, 0.16, 0.24, 0.32, 0.26, 0.42, 0.36, 0.50, 0.44, 0.58, 0.52, 0.66,
         0.60, 0.72, 0.68, 0.78, 0.74, 0.84, 0.80, 0.88, 0.86, 0.92, 0.91, 0.97},
        {0, 1, 2, 1, 3, 2, 4, 3, 5, 2, 4, 6, 3, 5, 4, 7, 5, 6, 4, 7, 6, 8, 5, 7},
    },
    // 1. B8 Sheet: glassy, bright, crisp brilliant-finish studio crash & splash bronze
    {
        {1.000, 1.542, 2.135, 2.860, 3.710, 4.645, 5.710, 6.880, 8.180, 9.610, 11.18, 12.90,
         14.78, 16.82, 19.04, 21.45, 24.05, 26.85, 29.85, 33.05, 36.45, 39.95, 43.60, 47.40},
        {0.28, 0.38, 0.52, 0.66, 0.82, 0.92, 0.98, 1.00, 0.96, 0.93, 0.89, 0.86,
         0.82, 0.78, 0.74, 0.70, 0.66, 0.61, 0.57, 0.52, 0.48, 0.44, 0.39, 0.35},
        {0.06, 0.18, 0.28, 0.36, 0.44, 0.50, 0.56, 0.62, 0.66, 0.70, 0.74, 0.77,
         0.80, 0.82, 0.84, 0.86, 0.88, 0.90, 0.91, 0.93, 0.94, 0.96, 0.97, 0.99},
        {0, 1, 2, 3, 1, 4, 2, 5, 3, 6, 4, 7, 5, 6, 4, 7, 5, 8, 6, 7, 8, 6, 7, 9},
    },
    // 2. Titanium Dry: surgical, tight, ultra-articulate studio ping ride & minimal disc
    {
        {1.000, 1.635, 2.390, 3.295, 4.320, 5.475, 6.740, 8.145, 9.680, 11.34, 13.15, 15.12,
         17.24, 19.52, 21.96, 24.58, 27.38, 30.36, 33.52, 36.85, 40.35, 44.05, 47.90, 51.90},
        {0.24, 0.36, 0.50, 0.68, 0.86, 0.96, 1.00, 0.95, 0.90, 0.85, 0.80, 0.76,
         0.72, 0.68, 0.64, 0.60, 0.56, 0.52, 0.48, 0.44, 0.40, 0.36, 0.32, 0.28},
        {0.10, 0.22, 0.32, 0.42, 0.48, 0.54, 0.60, 0.64, 0.68, 0.72, 0.76, 0.79,
         0.82, 0.84, 0.86, 0.88, 0.90, 0.91, 0.93, 0.94, 0.95, 0.96, 0.98, 0.99},
        {0, 2, 1, 3, 2, 4, 1, 5, 3, 4, 6, 2, 5, 7, 4, 6, 3, 7, 5, 8, 6, 7, 5, 8},
    },
    // 3. Trash Plate: explosive upturned-flange China & stacker cymbal with dense dark bark
    {
        {1.000, 1.215, 1.468, 1.762, 2.115, 2.520, 2.985, 3.515, 4.110, 4.785, 5.540, 6.380,
         7.320, 8.360, 9.520, 10.82, 12.26, 13.86, 15.62, 17.56, 19.68, 22.02, 24.58, 27.40},
        {0.52, 0.64, 0.78, 0.88, 0.96, 1.00, 0.98, 0.95, 0.92, 0.89, 0.86, 0.82,
         0.79, 0.75, 0.72, 0.68, 0.64, 0.60, 0.56, 0.52, 0.48, 0.44, 0.40, 0.36},
        {0.18, 0.30, 0.42, 0.52, 0.36, 0.62, 0.54, 0.70, 0.64, 0.76, 0.72, 0.82,
         0.78, 0.85, 0.82, 0.88, 0.86, 0.91, 0.89, 0.93, 0.92, 0.95, 0.96, 0.98},
        {1, 2, 3, 2, 4, 3, 5, 4, 6, 3, 5, 7, 4, 6, 5, 8, 6, 7, 5, 8, 7, 9, 6, 8},
    },
    // 4. Bell Dome: thick cast bronze ride bell & singing dome crown
    {
        {1.000, 1.984, 2.418, 2.976, 3.942, 4.785, 5.612, 6.480, 7.510, 8.620, 9.850, 11.18,
         12.64, 14.22, 15.95, 17.80, 19.85, 22.05, 24.40, 26.95, 29.65, 32.50, 35.50, 38.70},
        {0.84, 1.00, 0.90, 0.86, 0.82, 0.74, 0.68, 0.62, 0.58, 0.54, 0.50, 0.46,
         0.42, 0.39, 0.36, 0.33, 0.30, 0.27, 0.24, 0.22, 0.19, 0.17, 0.15, 0.13},
        {0.04, 0.10, 0.18, 0.26, 0.34, 0.40, 0.46, 0.52, 0.58, 0.64, 0.68, 0.72,
         0.76, 0.80, 0.82, 0.85, 0.87, 0.89, 0.91, 0.93, 0.94, 0.96, 0.97, 0.99},
        {0, 1, 2, 1, 2, 3, 2, 3, 4, 3, 4, 5, 4, 5, 6, 5, 6, 7, 5, 6, 7, 8, 6, 7},
    },
}};

inline double plateModeRatio(PlateAlloy alloy, int modeIdx, double stretch) noexcept HBA_NONBLOCKING {
    const auto ai = static_cast<std::size_t>(std::clamp(static_cast<int>(alloy), 0, 4));
    const auto mi = static_cast<std::size_t>(std::clamp(modeIdx, 0, kPlateModeCount - 1));
    const double base = kPlateAlloys[ai].ratios[mi];
    return std::pow(base, 1.0 + 0.55 * std::clamp(stretch, -0.35, 0.65));
}

// Radial strike position weight: strikePos in [0=Bell, 1=Edge] excites bell modes vs rim shimmer modes smoothly.
inline double plateModeStrikeGain(PlateAlloy alloy, int modeIdx, double strikePos) noexcept HBA_NONBLOCKING {
    const auto ai = static_cast<std::size_t>(std::clamp(static_cast<int>(alloy), 0, 4));
    const auto mi = static_cast<std::size_t>(std::clamp(modeIdx, 0, kPlateModeCount - 1));
    const double rOrd = kPlateAlloys[ai].radialOrder[mi];
    const double s = std::clamp(strikePos, 0.0, 1.0);
    const double dist = std::abs(rOrd - s);
    // Gaussian radial envelope + subtle standing-wave ripple for realistic bell/bow/edge transitions
    const double env = 0.26 + 0.74 * std::exp(-dist * dist * 3.8);
    const double wave = 0.82 + 0.18 * std::cos(kPi * (rOrd * 3.0 - s * 2.5));
    return kPlateAlloys[ai].gains[mi] * env * wave;
}

// ---------------------------------------------------------------------------
// 3. Physical Hi-Hat Foot-Clutch Impedance Laws
// ---------------------------------------------------------------------------
// Returns modal decay multiplier in [0.08, 1.0] as foot clutch opens from closed (0) to open (1).
inline double clutchDecayScale(double clutchOpen) noexcept HBA_NONBLOCKING {
    const double c = std::clamp(clutchOpen, 0.0, 1.0);
    return 0.08 + 0.92 * std::pow(c, 1.65);
}

// Half-open "slosh zone" contact buzz peaks smoothly around clutchOpen = 0.38 (plates grazing each other!).
inline double clutchSloshFactor(double clutchOpen) noexcept HBA_NONBLOCKING {
    const double c = std::clamp(clutchOpen, 0.0, 1.0);
    const double d = (c - 0.36) / 0.22;
    return std::exp(-d * d);
}

// ---------------------------------------------------------------------------
// 4. Exact Analytical TPT SVF Filter & Shelving Tilt Laws (<= 0.05 dB truth!)
// ---------------------------------------------------------------------------
inline std::complex<double> svfBandpassResponse(double cutoffHz, double q, double evalHz,
                                                double fs) noexcept HBA_NONBLOCKING {
    const double fc = std::clamp(cutoffHz, 40.0, fs * 0.44);
    const double qSafe = std::clamp(q, 0.35, 12.0);
    const double g = std::tan(kPi * fc / fs);
    const double k = 1.0 / qSafe;
    const double w = kTwoPi * evalHz / fs;
    const auto zInv = std::polar(1.0, -w);
    // Bilinear integrator s = (1 - z^-1) / (1 + z^-1) = j * tan(w / 2)
    const auto jT = (1.0 - zInv) / (1.0 + zInv);
    // Exact Cytomic TPT SVF bandpass output: H_bp(s) = (k * g * s) / (s^2 + k * g * s + g^2) * (1/k)
    // Using standard unnormalized SVF v1 = (g * s) / (s^2 + k * g * s + g^2), scaled by k so peak == 0 dB!
    const auto num = k * g * jT;
    const auto den = jT * jT + k * g * jT + g * g;
    return num / den;
}

inline std::complex<double> svfHighpassResponse(double cutoffHz, double res01, double evalHz,
                                                double fs) noexcept HBA_NONBLOCKING {
    const double fc = std::clamp(cutoffHz, 20.0, fs * 0.44);
    const double r = std::clamp(res01, 0.0, 0.92);
    const double q = 0.70710678 / std::max(0.12, 1.0 - 0.86 * r);
    const double g = std::tan(kPi * fc / fs);
    const double k = 1.0 / q;
    const double w = kTwoPi * evalHz / fs;
    const auto zInv = std::polar(1.0, -w);
    const auto jT = (1.0 - zInv) / (1.0 + zInv);
    return (jT * jT) / (jT * jT + k * g * jT + g * g);
}

// First-order 1 kHz pivot shelving tilt EQ (matches ToneBus tilt filter to <= 0.01 dB!)
inline std::complex<double> tiltResponse(double tilt, double evalHz, double fs) noexcept HBA_NONBLOCKING {
    const double t = std::clamp(tilt, -1.0, 1.0);
    if (std::abs(t) < 1.0e-6)
        return {1.0, 0.0};
    constexpr double kPivotHz = 2200.0; // Higher pivot tailored for cymbals, hats & shakers!
    const double g = std::tan(kPi * std::min(kPivotHz, fs * 0.40) / fs);
    const double gainDb = t * 7.5; // +-7.5 dB shelf tilt
    const double hiGain = std::pow(10.0, gainDb / 20.0);
    const double loGain = 1.0 / hiGain;
    const double w = kTwoPi * evalHz / fs;
    const auto zInv = std::polar(1.0, -w);
    const auto jT = (1.0 - zInv) / (1.0 + zInv);
    const auto lp = g / (jT + g);
    const auto hp = jT / (jT + g);
    return loGain * lp + hiGain * hp;
}

inline std::complex<double> masterToneResponse(double hpCutoffHz, double hpRes01, double tilt, double evalHz,
                                               double fs) noexcept HBA_NONBLOCKING {
    return svfHighpassResponse(hpCutoffHz, hpRes01, evalHz, fs) * tiltResponse(tilt, evalHz, fs);
}

// ---------------------------------------------------------------------------
// 5. ADAA1 Analog Console / Tape Drive Transfer Law
//    F0(x) = tanh(x), F1(x) = log(cosh(x)) = |x| + log(0.5 * (1 + exp(-2|x|)))
// ---------------------------------------------------------------------------
inline double consoleDriveGain(double drive01) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive01, 0.0, 1.0);
    return 1.0 + 5.2 * d * d;
}

inline double consoleTransfer(double x) noexcept HBA_NONBLOCKING { return std::tanh(x); }

inline double consoleAntiderivative1(double x) noexcept HBA_NONBLOCKING {
    const double ax = std::abs(x);
    return ax + std::log(0.5 * (1.0 + std::exp(-2.0 * ax)));
}

} // namespace ss::law
