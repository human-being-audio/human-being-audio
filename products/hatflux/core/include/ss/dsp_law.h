// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux analytical DSP laws: shared 1:1 between real-time engine, GPU UI displays, and <= 0.05 dB truth tests.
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
// 2. Bronze Cymbal Plate
//    Six FM pairs feed sixteen resonant body bands, the stick rings three narrower ones, and three rivets sizzle on
//    top. The engine tunes itself from these, and the editor draws them.
// ---------------------------------------------------------------------------
inline constexpr int kPlateBands = 16;
inline constexpr int kPlateStickBands = 3;
inline constexpr int kPlateFmPairs = 6;
inline constexpr int kPlateRivets = 3;

// One hit on the plate as it rings now: the tuning, note and bend included, and where and how it was struck.
struct PlateHit {
    PlateAlloy alloy = PlateAlloy::b20Bronze;
    double pitchHz = 340.0;
    double stretch = 0.10;
    double shimmer = 0.42;
    double strike = 0.58; // 0 = bell, 1 = edge
    double hardness = 0.60;
    double open = 0.18;
    bool brush = false;
};

struct PlateBand {
    double hz = 0.0; // 0 = silent
    double q = 1.0;
    double gain = 0.0;
};

inline std::size_t plateAlloyIndex(PlateAlloy alloy) noexcept HBA_NONBLOCKING {
    return static_cast<std::size_t>(std::clamp(static_cast<int>(alloy), 0, 4));
}

inline double platePitch(const PlateHit& hit) noexcept HBA_NONBLOCKING {
    return std::clamp(hit.pitchHz, 120.0, 1600.0);
}

// Nothing in the plate sounds from here up.
inline double plateTopHz(double fs) noexcept HBA_NONBLOCKING { return fs * 0.435; }

inline PlateBand plateBand(const PlateHit& hit, int band, double fs) noexcept HBA_NONBLOCKING {
    constexpr std::array<std::array<double, kPlateBands>, 5> kRatios{{
        {1.82, 2.54, 3.31, 4.19, 5.12, 6.28, 7.64, 9.15, 10.88, 12.90, 15.25, 17.90, 21.10, 24.80, 29.20, 34.40},
        {2.15, 2.98, 3.92, 5.05, 6.32, 7.78, 9.45, 11.30, 13.40, 15.80, 18.55, 21.65, 25.20, 29.10, 33.60, 38.80},
        {2.35, 3.28, 4.42, 5.72, 7.22, 8.95, 10.90, 13.05, 15.50, 18.20, 21.25, 24.60, 28.35, 32.50, 37.10, 42.20},
        {1.45, 1.96, 2.52, 3.18, 3.95, 4.82, 5.84, 6.98, 8.35, 9.92, 11.75, 13.85, 16.30, 19.10, 22.40, 26.20},
        {1.98, 2.42, 2.98, 3.94, 4.79, 5.61, 6.48, 7.51, 8.62, 9.85, 11.18, 12.64, 14.22, 15.95, 17.80, 20.10},
    }};
    constexpr std::array<std::array<double, kPlateBands>, 5> kQ{{
        {4.6, 5.0, 5.4, 5.8, 6.2, 6.4, 6.2, 5.9, 5.6, 5.2, 4.8, 4.4, 4.0, 3.6, 3.3, 3.0}, // B20 Bronze
        {4.4, 4.8, 5.2, 5.6, 5.8, 5.8, 5.5, 5.2, 4.9, 4.6, 4.2, 3.9, 3.6, 3.3, 3.1, 2.9}, // B8 Sheet
        {5.4, 5.8, 6.2, 6.4, 6.4, 6.2, 5.8, 5.4, 5.0, 4.6, 4.2, 3.9, 3.6, 3.3, 3.1, 2.9}, // Titanium Dry
        {5.0, 5.4, 5.8, 6.0, 6.2, 6.0, 5.8, 5.4, 5.0, 4.6, 4.3, 4.0, 3.7, 3.4, 3.2, 3.0}, // Trash China
        {9.5, 9.8, 9.4, 8.8, 8.0, 7.2, 6.6, 6.0, 5.5, 5.0, 4.6, 4.2, 3.9, 3.6, 3.3, 3.0}, // Bell Dome
    }};
    constexpr std::array<std::array<double, kPlateBands>, 5> kGain{{
        {0.18, 0.30, 0.44, 0.60, 0.80, 0.94, 1.00, 0.96, 0.92, 0.86, 0.80, 0.72, 0.62, 0.50, 0.38, 0.28},
        {0.14, 0.24, 0.38, 0.56, 0.76, 0.90, 1.00, 1.00, 0.96, 0.92, 0.86, 0.78, 0.68, 0.58, 0.46, 0.34},
        {0.12, 0.22, 0.38, 0.62, 0.86, 1.00, 0.96, 0.90, 0.82, 0.74, 0.66, 0.56, 0.46, 0.36, 0.28, 0.20},
        {0.38, 0.58, 0.80, 0.96, 1.00, 0.94, 0.88, 0.80, 0.74, 0.66, 0.58, 0.50, 0.42, 0.34, 0.26, 0.20},
        {0.82, 0.94, 1.00, 0.90, 0.80, 0.72, 0.64, 0.56, 0.48, 0.42, 0.36, 0.30, 0.25, 0.20, 0.16, 0.13},
    }};
    const auto ai = plateAlloyIndex(hit.alloy);
    const auto ub = static_cast<std::size_t>(band);
    const double stretchPow = 1.0 + 0.30 * std::clamp(hit.stretch, -0.35, 0.65);
    const double fc = platePitch(hit) * std::pow(kRatios[ai][ub], stretchPow) * (0.92 + 0.16 * hit.strike);
    if (fc >= plateTopHz(fs))
        return {};
    return {fc, kQ[ai][ub] * (1.06 - 0.14 * hit.shimmer), kGain[ai][ub]};
}

// How far a hit at `velocity` drives one band.
inline double plateBandDrive(const PlateHit& hit, int band, double velocity) noexcept HBA_NONBLOCKING {
    const bool dome = hit.alloy == PlateAlloy::bellDome;
    const double sp = hit.strike;
    const double openWeight = 0.48 + 0.52 * hit.open;
    const double edgeWeight = dome ? (0.48 + 0.44 * sp) : (0.66 + 0.40 * sp);
    const double normB = static_cast<double>(band) / static_cast<double>(kPlateBands - 1);
    const double strikeTilt = dome ? (1.12 - 0.42 * normB + 0.45 * sp * normB)
                                   : (0.60 + 0.54 * normB * (0.35 + 0.65 * sp) + 0.24 * hit.hardness * normB);
    return std::min(1.35, velocity * openWeight * edgeWeight * strikeTilt);
}

inline double plateBandPan(int band, double panSpread) noexcept HBA_NONBLOCKING {
    const double normB = static_cast<double>(band) / static_cast<double>(kPlateBands - 1);
    return ((band & 1) ? -1.0 : 1.0) * (0.14 + 0.24 * normB) * panSpread;
}

inline bool plateHitsBell(const PlateHit& hit) noexcept HBA_NONBLOCKING {
    return hit.alloy == PlateAlloy::bellDome || hit.strike < 0.22;
}

inline bool plateHitsBow(const PlateHit& hit) noexcept HBA_NONBLOCKING {
    return !plateHitsBell(hit) && hit.strike < 0.68 && hit.open > 0.52;
}

// The level of the stick's three bands together. A brush and a closed pair ring none.
inline double plateStickLevel(const PlateHit& hit) noexcept HBA_NONBLOCKING {
    if (hit.brush || hit.open < 0.40)
        return 0.0;
    if (hit.alloy == PlateAlloy::bellDome)
        return 0.78 * (1.0 - 0.45 * hit.strike);
    if (plateHitsBell(hit))
        return 0.52;
    if (plateHitsBow(hit))
        return (hit.alloy == PlateAlloy::titaniumDry ? 0.48 : 0.36) * std::clamp(1.05 - 0.65 * hit.strike, 0.35, 1.0);
    return 0.14;
}

inline PlateBand plateStickBand(const PlateHit& hit, int band, double fs) noexcept HBA_NONBLOCKING {
    constexpr std::array<double, kPlateStickBands> kBellR{2.02, 3.38, 5.12};
    constexpr std::array<double, kPlateStickBands> kBowR{6.15, 9.45, 13.80};
    constexpr std::array<double, kPlateStickBands> kEdgeR{7.40, 11.80, 16.90};
    constexpr std::array<double, kPlateStickBands> kBellQ{19.0, 17.5, 14.0};
    constexpr std::array<double, kPlateStickBands> kBowQ{11.5, 10.5, 8.8};
    constexpr std::array<double, kPlateStickBands> kEdgeQ{6.5, 5.8, 5.0};
    constexpr std::array<double, kPlateStickBands> kGain{0.75, 1.00, 0.68};
    const auto up = static_cast<std::size_t>(band);
    const bool bell = plateHitsBell(hit);
    const bool bow = plateHitsBow(hit);
    const double ratio = bell ? kBellR[up] : (bow ? kBowR[up] : kEdgeR[up]);
    const double fc = platePitch(hit) * ratio * (0.94 + 0.12 * hit.hardness);
    if (fc >= plateTopHz(fs) || plateStickLevel(hit) <= 0.001)
        return {};
    const double q = bell ? kBellQ[up] : (bow ? kBowQ[up] : kEdgeQ[up]);
    return {fc, (hit.alloy == PlateAlloy::bellDome) ? q * 1.15 : q * (bell ? 0.80 : 1.0), kGain[up]};
}

struct PlateFmPair {
    double carrierHz = 0.0;
    double modulatorHz = 0.0;
};

inline PlateFmPair plateFmPair(const PlateHit& hit, int pair, double fs) noexcept HBA_NONBLOCKING {
    constexpr std::array<std::array<double, kPlateFmPairs>, 5> kCarriers{{
        {612.0, 937.0, 1384.0, 1941.0, 2718.0, 3690.0},  // B20 Bronze (ref 380 Hz)
        {720.0, 1110.0, 1650.0, 2340.0, 3290.0, 4480.0}, // B8 Sheet (ref 440 Hz)
        {840.0, 1310.0, 1980.0, 2840.0, 3960.0, 5420.0}, // Titanium Dry (ref 480 Hz)
        {485.0, 742.0, 1090.0, 1525.0, 2140.0, 2980.0},  // Trash Plate China (ref 310 Hz)
        {920.0, 1480.0, 2190.0, 3120.0, 4340.0, 5880.0}, // Bell Dome (ref 560 Hz)
    }};
    constexpr std::array<std::array<double, kPlateFmPairs>, 5> kModulators{{
        {863.0, 1421.0, 2117.0, 3049.0, 4283.0, 5811.0},
        {1030.0, 1690.0, 2510.0, 3620.0, 5110.0, 6940.0},
        {1210.0, 1990.0, 3040.0, 4410.0, 6180.0, 8450.0},
        {695.0, 1120.0, 1680.0, 2410.0, 3420.0, 4760.0},
        {1380.0, 2240.0, 3360.0, 4820.0, 6680.0, 8950.0},
    }};
    constexpr std::array<double, 5> kRefPitch{380.0, 440.0, 480.0, 310.0, 560.0};
    const auto ai = plateAlloyIndex(hit.alloy);
    const auto ui = static_cast<std::size_t>(pair);
    const double scale = std::clamp(platePitch(hit) / kRefPitch[ai], 0.45, 2.20);
    const double tilt = 1.0 + 0.16 * std::clamp(hit.stretch, -0.35, 0.65);
    const double top = plateTopHz(fs) * 0.90;
    return {std::min(kCarriers[ai][ui] * scale * std::pow(tilt, 0.22 * pair), top),
            std::min(kModulators[ai][ui] * scale * std::pow(tilt, 0.25 * pair), top)};
}

inline double plateRivetHz(int rivet, double fs) noexcept HBA_NONBLOCKING {
    constexpr std::array<double, kPlateRivets> kHz{8240.0, 10980.0, 13850.0};
    return std::min(kHz[static_cast<std::size_t>(rivet)], plateTopHz(fs));
}

// The tone one bounce of a rivet adds, at `amount` of rivets on a plate moving by `motion`.
inline double plateRivetKick(int rivet, double amount, double motion) noexcept HBA_NONBLOCKING {
    constexpr std::array<double, kPlateRivets> kGain{0.32, 0.26, 0.20};
    return (0.14 + 0.34 * motion) * amount * kGain[static_cast<std::size_t>(rivet)];
}

// What the bands, the stick's bands and the right side's detuning come to in the plate's sum.
inline constexpr double kPlateWashGain = 0.44;
inline constexpr double kPlateStickGain = 1.65;
inline constexpr double kPlateRivetGain = 0.45;
inline constexpr double kPlateBandDetune = 1.009;
inline constexpr double kPlateStickDetune = 1.006;
inline constexpr double kPlateHighpassHz = 225.0;

// How the stick's bands hear the FM pairs as a hit at full velocity lands, and how loud they start.
inline double plateStickPickup(const PlateHit& hit) noexcept HBA_NONBLOCKING {
    return 0.85 * 1.45 * (0.45 + 0.55 * hit.hardness);
}
inline double plateStickRing(const PlateHit& hit) noexcept HBA_NONBLOCKING { return 0.42 + 0.58 * hit.open; }

// ---------------------------------------------------------------------------
// 3. Physical Hi-Hat Foot-Clutch Impedance Laws
// ---------------------------------------------------------------------------
// Returns the decay multiplier in [0.08, 1.0] as foot clutch opens from closed (0) to open (1).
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
//    (UI display & offline truth-test helpers; not called on the audio thread.)
// ---------------------------------------------------------------------------
inline std::complex<double> bandpassResponse(double fc, double q, double evalHz, double fs) noexcept {
    const double g = std::tan(kPi * fc / fs);
    const double k = 1.0 / q;
    // Bilinear integrator s = (1 - z^-1) / (1 + z^-1) = j * tan(pi * evalHz / fs)
    const std::complex<double> jT{0.0, std::tan(kPi * std::clamp(evalHz, 0.0, fs * 0.49) / fs)};
    const auto num = k * g * jT;
    const auto den = jT * jT + k * g * jT + g * g;
    return num / den;
}

inline std::complex<double> svfBandpassResponse(double cutoffHz, double q, double evalHz, double fs) noexcept {
    return bandpassResponse(std::clamp(cutoffHz, 40.0, fs * 0.44), std::clamp(q, 0.35, 12.0), evalHz, fs);
}

// How far each part of the plate is driven at one moment: its bands by `band`, its stick bands by `stick`.
struct PlateDrive {
    std::array<double, kPlateBands> band{};
    double stick = 0.0;
};

// The moment a hit at full velocity lands on a still plate.
inline PlateDrive plateDriveAtHit(const PlateHit& hit) noexcept {
    PlateDrive drive;
    for (int b = 0; b < kPlateBands; ++b)
        drive.band[static_cast<std::size_t>(b)] = plateBandDrive(hit, b, 1.0);
    drive.stick = plateStickPickup(hit) * plateStickRing(hit);
    return drive;
}

// What one side of the plate (0 = left, 1 = right) makes of its FM pairs at `evalHz`.
inline std::complex<double> plateResponse(const PlateHit& hit, const PlateDrive& drive, int side, double panSpread,
                                          double evalHz, double fs) noexcept {
    const double top = plateTopHz(fs);
    std::complex<double> wash{}, stick{};
    for (int b = 0; b < kPlateBands; ++b) {
        const auto band = plateBand(hit, b, fs);
        if (band.hz <= 0.0)
            continue;
        const double pan = plateBandPan(b, panSpread);
        const double hz = side == 0 ? band.hz : std::min(band.hz * kPlateBandDetune, top);
        wash += bandpassResponse(hz, band.q, evalHz, fs) * band.gain * drive.band[static_cast<std::size_t>(b)] *
                (side == 0 ? 1.0 - pan : 1.0 + pan);
    }
    for (int p = 0; p < kPlateStickBands; ++p) {
        const auto band = plateStickBand(hit, p, fs);
        if (band.hz <= 0.0)
            continue;
        const double hz = side == 0 ? band.hz : std::min(band.hz * kPlateStickDetune, top);
        stick += bandpassResponse(hz, band.q, evalHz, fs) * band.gain;
    }
    const auto sum = wash * kPlateWashGain + stick * kPlateStickGain * plateStickLevel(hit) * drive.stick;
    const double pole = std::exp(-kTwoPi * kPlateHighpassHz / fs);
    const auto z1 = std::polar(1.0, -kTwoPi * evalHz / fs);
    return sum * pole * (1.0 - z1) / (1.0 - pole * z1);
}

inline std::complex<double> svfHighpassResponse(double cutoffHz, double res01, double evalHz, double fs) noexcept {
    const double fc = std::clamp(cutoffHz, 20.0, fs * 0.44);
    const double r = std::clamp(res01, 0.0, 0.92);
    const double q = 0.70710678 / std::max(0.12, 1.0 - 0.86 * r);
    const double g = std::tan(kPi * fc / fs);
    const double k = 1.0 / q;
    const std::complex<double> jT{0.0, std::tan(kPi * std::clamp(evalHz, 0.0, fs * 0.49) / fs)};
    return (jT * jT) / (jT * jT + k * g * jT + g * g);
}

// First-order 2.2 kHz pivot shelving tilt EQ (matches ToneBus tilt filter to <= 0.01 dB!)
inline std::complex<double> tiltResponse(double tilt, double evalHz, double fs) noexcept {
    const double t = std::clamp(tilt, -1.0, 1.0);
    if (std::abs(t) < 1.0e-6)
        return {1.0, 0.0};
    constexpr double kPivotHz = 2200.0; // Higher pivot tailored for cymbals, hats & shakers!
    const double g = std::tan(kPi * std::min(kPivotHz, fs * 0.40) / fs);
    const double gainDb = t * 7.5; // +-7.5 dB shelf tilt
    const double hiGain = std::pow(10.0, gainDb / 20.0);
    const double loGain = 1.0 / hiGain;
    const std::complex<double> jT{0.0, std::tan(kPi * std::clamp(evalHz, 0.0, fs * 0.49) / fs)};
    const auto lp = g / (jT + g);
    const auto hp = jT / (jT + g);
    return loGain * lp + hiGain * hp;
}

inline std::complex<double> masterToneResponse(double hpCutoffHz, double hpRes01, double tilt, double evalHz,
                                               double fs) noexcept {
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
