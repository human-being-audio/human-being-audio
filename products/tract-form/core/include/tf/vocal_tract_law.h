// SPDX-License-Identifier: AGPL-3.0-or-later
// Physical & acoustic vocal-tract laws shared by the real-time engine (engine/src/vocal_tract.h),
// the Hero X/Y + Tract UI (ui/src/stage.cpp, deck.cpp, graph_curves.cpp), and PictureTruthTests.
//
// Three zero-hollowing, unity-DC vocal-tract engines driven continuously by (X, Y), Size and Focus:
//   Tube    — 10-section physical Kelly-Lochbaum acoustic waveguide with exact closed-form DC lock.
//   Formant — 4-stage cascaded all-pole resonant low-pass vocal tube (zero inter-formant notches).
//   Cavity  — 6-pole polar-morphed acoustic bass/vocal cavity (2 peaking body stages + resonant LP).
#pragma once

#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>

namespace tf {

inline constexpr int kTubeSections = 10;
inline constexpr int kTubeJunctions = kTubeSections - 1;
inline constexpr int kMaxTubeSectionDelay = 512; // supports up to 3.072 MHz (192k x 16x) at -12 st
inline constexpr int kCascadeStages = 4;
inline constexpr int kCavityStages = 3;

enum class VocalTractMode : std::uint8_t { tube, formant, cavity };

using TubeAreas = std::array<double, kTubeSections>;
using TubeReflections = std::array<double, kTubeJunctions>;

inline constexpr double kTubeGlottisReflection = 0.72;
inline constexpr double kTubeWallLpHz = 6500.0;
inline constexpr double kTubeLipLpHz = 3600.0;
inline constexpr double kTubeBaseLengthCm = 17.5;
inline constexpr double kTubeSpeedCmPerSec = 35000.0;
inline constexpr double kTractMaxCutoffRatio = 0.44;

// Anatomical cross-sectional area profiles (cm^2) along 10 equal-length vocal-tract sections
// from glottis (0) through pharynx, velum, palate, alveolar ridge to lips (9).
inline constexpr std::array<TubeAreas, 5> kTubeVowelAreas{{
    {{2.2, 2.8, 3.8, 4.2, 2.0, 0.75, 1.4, 3.6, 2.4, 0.65}}, // X = 0.00 : oo (u)
    {{2.0, 1.5, 1.3, 1.7, 2.5, 3.2, 4.5, 5.2, 3.0, 1.20}},  // X = 0.25 : oh (o)
    {{1.8, 1.0, 0.9, 1.2, 2.3, 4.2, 6.2, 7.0, 6.5, 5.50}},  // X = 0.50 : ah (a)
    {{2.2, 1.6, 1.8, 2.8, 4.4, 5.2, 4.8, 4.6, 5.2, 5.80}},  // X = 0.75 : ae (æ)
    {{2.5, 3.4, 4.6, 4.2, 2.6, 1.6, 1.8, 3.0, 4.2, 4.40}},  // X = 1.00 : eh (e)
}};
inline constexpr TubeAreas kTubeEeAreas{{2.8, 4.2, 5.2, 4.6, 2.2, 0.85, 0.65, 1.1, 2.2, 3.00}};
// Indexed in choices::vowel order: 0:a, 1:æ, 2:e, 3:i, 4:o, 5:u.
inline constexpr std::array<TubeAreas, 6> kTubeByVowel{{
    kTubeVowelAreas[2], // a
    kTubeVowelAreas[3], // æ
    kTubeVowelAreas[4], // e
    kTubeEeAreas,       // i
    kTubeVowelAreas[1], // o
    kTubeVowelAreas[0], // u
}};
inline constexpr TubeAreas kTubeClosedAreas{{2.4, 2.6, 2.8, 2.8, 2.5, 2.2, 2.0, 1.8, 1.4, 0.85}};

// Continuous 2D log-area vocal-tract profile at X and Y.
// Default endpoints (u -> e) walk the full 5-vowel spline (oo -> oh -> ah -> ae -> eh);
// any custom (vowelA, vowelB) pair morphs cleanly between those two anatomical vowels.
inline TubeAreas tubeAreasAt(double x, double y, int vowelA = 5, int vowelB = 2) noexcept HBA_NONBLOCKING {
    const double xc = std::clamp(x, 0.0, 1.0);
    const double yc = std::clamp(y, 0.0, 1.0);
    const int va = std::clamp(vowelA, 0, 5);
    const int vb = std::clamp(vowelB, 0, 5);
    TubeAreas out{};
    if (va == 5 && vb == 2) {
        const double pos = xc * static_cast<double>(kTubeVowelAreas.size() - 1);
        const auto idx = std::min(static_cast<std::size_t>(pos), kTubeVowelAreas.size() - 2);
        const double frac = pos - static_cast<double>(idx);
        const auto& a0 = kTubeVowelAreas[idx];
        const auto& a1 = kTubeVowelAreas[idx + 1];
        for (std::size_t k = 0; k < kTubeSections; ++k) {
            const double vx = std::exp((1.0 - frac) * std::log(a0[k]) + frac * std::log(a1[k]));
            out[k] = std::exp((1.0 - yc) * std::log(kTubeClosedAreas[k]) + yc * std::log(vx));
        }
    } else {
        const auto& a0 = kTubeByVowel[static_cast<std::size_t>(va)];
        const auto& a1 = kTubeByVowel[static_cast<std::size_t>(vb)];
        for (std::size_t k = 0; k < kTubeSections; ++k) {
            const double vx = std::exp((1.0 - xc) * std::log(a0[k]) + xc * std::log(a1[k]));
            out[k] = std::exp((1.0 - yc) * std::log(kTubeClosedAreas[k]) + yc * std::log(vx));
        }
    }
    return out;
}

// Passive pressure-wave reflection coefficients r_i = (A_i - A_{i+1}) / (A_i + A_{i+1}).
inline TubeReflections tubeReflections(const TubeAreas& a) noexcept HBA_NONBLOCKING {
    TubeReflections r{};
    for (std::size_t i = 0; i < kTubeJunctions; ++i)
        r[i] = std::clamp((a[i] - a[i + 1]) / std::max(a[i] + a[i + 1], 1.0e-6), -0.88, 0.88);
    return r;
}

inline double tubeWallLoss(double focus) noexcept HBA_NONBLOCKING {
    return 0.962 + 0.030 * std::clamp(focus, 0.0, 1.0);
}

inline double tubeLipReflection(double focus) noexcept HBA_NONBLOCKING {
    return -(0.60 + 0.24 * std::clamp(focus, 0.0, 1.0));
}

// One-way propagation delay per section in samples at osRate; negative sizeSemitones lengthens the throat.
inline double tubeSectionDelaySamples(double sizeSemitones, double osRate) noexcept HBA_NONBLOCKING {
    const double lengthCm = std::clamp(kTubeBaseLengthCm * std::exp2(-sizeSemitones / 12.0), 8.0, 36.0);
    const double secSamples = (lengthCm / kTubeSpeedCmPerSec) / static_cast<double>(kTubeSections) * osRate;
    return std::clamp(secSamples, 1.0, static_cast<double>(kMaxTubeSectionDelay - 2));
}

inline double tubeOnePoleCoef(double hz, double osRate) noexcept HBA_NONBLOCKING {
    return 1.0 - std::exp(-hba::dsp::kTwoPi * std::min(hz, 0.45 * osRate) / std::max(osRate, 1000.0));
}

// Exact closed-form DC transmission gain of the 10-section Kelly-Lochbaum waveguide (z = 1).
// Dividing radiated output by this locks sub-bass gain to exact 0.000 dB across the entire X/Y plane.
inline double klDcGain(const TubeReflections& r, double wallLoss, double rGlottis,
                       double rLip) noexcept HBA_NONBLOCKING {
    double fNext = 1.0;
    double bNext = rLip * wallLoss;
    for (int i = kTubeJunctions - 1; i >= 0; --i) {
        const double bArr = wallLoss * bNext;
        const double ri = r[static_cast<std::size_t>(i)];
        const double fArr = (fNext + ri * bArr) / (1.0 + ri);
        bNext = ri * fArr + (1.0 - ri) * bArr;
        fNext = fArr / wallLoss;
    }
    const double xIn = fNext - rGlottis * wallLoss * bNext;
    const double yOut = (1.0 - rLip) * wallLoss;
    return std::abs(xIn) > 1.0e-9 ? (yOut / xIn) : 1.0;
}

// Exact complex transfer function H(e^{jw}) of the Kelly-Lochbaum waveguide matching engine/src/vocal_tract.h.
inline std::complex<double> klResponseAt(const TubeReflections& r, double delaySamples, double wallLoss,
                                         double rGlottis, double rLip, double invDc, double hz,
                                         double osRate) noexcept {
    using C = std::complex<double>;
    const double d = std::clamp(delaySamples, 1.0, static_cast<double>(kMaxTubeSectionDelay - 2));
    const int di = static_cast<int>(d);
    const double df = d - static_cast<double>(di);
    const double w = hba::dsp::kTwoPi * std::clamp(hz, 0.0, 0.499 * osRate) / osRate;
    const C zInv = std::polar(1.0, -w);
    const C D = std::polar(1.0, -w * static_cast<double>(di)) * ((1.0 - df) + df * zInv);
    const double wallC = tubeOnePoleCoef(kTubeWallLpHz, osRate);
    const C hWall = wallC / (C{1.0, 0.0} - (1.0 - wallC) * zInv);
    const C Df = D * wallLoss * (0.72 + 0.28 * hWall);
    const C Db = D * wallLoss;
    const double lipC = tubeOnePoleCoef(kTubeLipLpHz, osRate);
    const C hLip = lipC / (C{1.0, 0.0} - (1.0 - lipC) * zInv);

    C fNext{1.0, 0.0};
    C bNext = rLip * Df;
    for (int i = kTubeJunctions - 1; i >= 0; --i) {
        const C bArr = Db * bNext;
        const double ri = r[static_cast<std::size_t>(i)];
        const C fArr = (fNext + ri * bArr) / (1.0 + ri);
        bNext = ri * fArr + (1.0 - ri) * bArr;
        fNext = fArr / Df;
    }
    const C xIn = fNext - rGlottis * Db * bNext;
    const C yOut = (1.0 - rLip) * Df * invDc * hLip;
    return std::abs(xIn) > 1.0e-12 ? (yOut / xIn) : C{1.0, 0.0};
}

// Mode 2: 4-Stage Cascaded All-Pole Resonant Formant Tube (series TPT SVF low-pass stages, unity DC gain).
struct FormantCascadeTargets {
    std::array<double, kCascadeStages> hz{};
    std::array<double, kCascadeStages> g{};
    std::array<double, kCascadeStages> k{}; // damping 1/Q
    double gain = 1.0;                      // gentle loudness trim at high Q
};

inline constexpr std::array<std::array<double, kCascadeStages>, 5> kCascadeOpenHz{{
    {{290.0, 680.0, 2250.0, 3200.0}},  // X = 0.00 : oo
    {{440.0, 860.0, 2380.0, 3300.0}},  // X = 0.25 : oh
    {{680.0, 1150.0, 2480.0, 3400.0}}, // X = 0.50 : ah
    {{620.0, 1650.0, 2450.0, 3480.0}}, // X = 0.75 : ae
    {{460.0, 1880.0, 2550.0, 3550.0}}, // X = 1.00 : eh
}};
inline constexpr std::array<double, kCascadeStages> kCascadeEeHz{{290.0, 2220.0, 2980.0, 3650.0}};
inline constexpr std::array<std::array<double, kCascadeStages>, 6> kCascadeByVowel{{
    kCascadeOpenHz[2], // a
    kCascadeOpenHz[3], // æ
    kCascadeOpenHz[4], // e
    kCascadeEeHz,      // i
    kCascadeOpenHz[1], // o
    kCascadeOpenHz[0], // u
}};
inline constexpr std::array<double, kCascadeStages> kCascadeClosedHz{{250.0, 560.0, 1350.0, 2300.0}};

inline FormantCascadeTargets formantCascadeTargets(double x, double y, double sizeSemitones, double focus,
                                                   double osRate, int vowelA = 5,
                                                   int vowelB = 2) noexcept HBA_NONBLOCKING {
    const double xc = std::clamp(x, 0.0, 1.0);
    const double yc = std::clamp(y, 0.0, 1.0);
    const double fc = std::clamp(focus, 0.0, 1.0);
    const double scale = std::exp2(std::clamp(sizeSemitones, -24.0, 24.0) / 12.0);
    const int va = std::clamp(vowelA, 0, 5);
    const int vb = std::clamp(vowelB, 0, 5);
    const bool fullSpline = va == 5 && vb == 2;
    const double pos = xc * static_cast<double>(kCascadeOpenHz.size() - 1);
    const auto idx = std::min(static_cast<std::size_t>(pos), kCascadeOpenHz.size() - 2);
    const double frac = pos - static_cast<double>(idx);

    constexpr std::array<double, kCascadeStages> kBaseQ{{1.25, 1.40, 1.55, 1.20}};
    constexpr std::array<double, kCascadeStages> kSpanQ{{3.60, 4.40, 4.20, 2.80}};
    const double qOpen = 0.35 + 0.65 * yc;
    FormantCascadeTargets t{};
    for (std::size_t i = 0; i < kCascadeStages; ++i) {
        const double openHz = fullSpline
                                  ? std::exp((1.0 - frac) * std::log(kCascadeOpenHz[idx][i]) +
                                             frac * std::log(kCascadeOpenHz[idx + 1][i]))
                                  : std::exp((1.0 - xc) * std::log(kCascadeByVowel[static_cast<std::size_t>(va)][i]) +
                                             xc * std::log(kCascadeByVowel[static_cast<std::size_t>(vb)][i]));
        const double baseHz = std::exp((1.0 - yc) * std::log(kCascadeClosedHz[i]) + yc * std::log(openHz));
        t.hz[i] = std::clamp(baseHz * scale, 60.0, kTractMaxCutoffRatio * osRate);
        t.g[i] = hba::dsp::SvfCoefs::prewarp(t.hz[i], osRate);
        const double q = kBaseQ[i] + kSpanQ[i] * fc * qOpen;
        t.k[i] = 1.0 / q;
    }
    // Keep overall perceived loudness steady while sub-bass stays firm.
    t.gain = 1.0 / (1.0 + 0.22 * fc * yc);
    return t;
}

inline std::complex<double> formantCascadeResponseAt(const FormantCascadeTargets& t, double hz,
                                                     double osRate) noexcept {
    using C = std::complex<double>;
    const double tanF = std::tan(hba::dsp::kPi * std::clamp(hz, 0.0, 0.499 * osRate) / osRate);
    C h{t.gain, 0.0};
    for (std::size_t i = 0; i < kCascadeStages; ++i) {
        const C s{0.0, tanF / std::max(t.g[i], 1.0e-7)};
        h *= C{1.0, 0.0} / (s * s + t.k[i] * s + C{1.0, 0.0});
    }
    return h;
}

// Mode 3: 6-Pole Polar-Morphed Acoustic Bass/Vocal Morph Cavity.
// Two polar-morphed peaking body resonators + one warm resonant low-pass ceiling, unity DC gain.
struct CavityTargets {
    std::array<double, kCavityStages> hz{};
    std::array<double, kCavityStages> g{};
    std::array<double, kCavityStages> k{};
    std::array<double, 2> bellMix{}; // (G - 1) * k for stages 0 & 1; stage 2 is a resonant LP
    double gain = 1.0;
};

struct CavityCorner {
    double f1, q1, db1; // lower vocal/chest body peak
    double f2, q2, db2; // upper vocal/formant peak
    double fLp, qLp;    // warm acoustic low-pass ceiling
};

// Clean-room 4-corner 2D acoustic cavity plane:
//   (0,0) Deep Chest   | (1,0) Woody Body
//   (0,1) Liquid Ooh   | (1,1) Open Vocal
inline constexpr CavityCorner kCavityBL{195.0, 1.8, 5.5, 520.0, 2.2, 3.0, 620.0, 0.95};
inline constexpr CavityCorner kCavityBR{320.0, 2.2, 6.0, 920.0, 2.6, 5.0, 1280.0, 1.15};
inline constexpr CavityCorner kCavityTL{370.0, 2.6, 7.5, 860.0, 3.0, 6.5, 2400.0, 1.35};
inline constexpr CavityCorner kCavityTR{600.0, 3.0, 8.0, 1580.0, 3.6, 7.5, 3100.0, 1.45};

inline constexpr std::array<double, 6> kCavityVowelPos{{0.50, 0.75, 1.00, 0.92, 0.25, 0.00}};

inline CavityTargets cavityTargets(double x, double y, double sizeSemitones, double focus, double osRate,
                                   int vowelA = 5, int vowelB = 2) noexcept HBA_NONBLOCKING {
    const int va = std::clamp(vowelA, 0, 5);
    const int vb = std::clamp(vowelB, 0, 5);
    const double xRaw = std::clamp(x, 0.0, 1.0);
    const double xc = (va == 5 && vb == 2) ? xRaw
                                           : std::clamp((1.0 - xRaw) * kCavityVowelPos[static_cast<std::size_t>(va)] +
                                                            xRaw * kCavityVowelPos[static_cast<std::size_t>(vb)],
                                                        0.0, 1.0);
    const double yc = std::clamp(y, 0.0, 1.0);
    const double fc = std::clamp(focus, 0.0, 1.0);
    const double scale = std::exp2(std::clamp(sizeSemitones, -24.0, 24.0) / 12.0);

    const auto bilerpLog = [&](double bl, double br, double tl, double tr) noexcept {
        const double b = std::exp((1.0 - xc) * std::log(bl) + xc * std::log(br));
        const double t = std::exp((1.0 - xc) * std::log(tl) + xc * std::log(tr));
        return std::exp((1.0 - yc) * std::log(b) + yc * std::log(t));
    };
    const auto bilerpLin = [&](double bl, double br, double tl, double tr) noexcept {
        const double b = (1.0 - xc) * bl + xc * br;
        const double t = (1.0 - xc) * tl + xc * tr;
        return (1.0 - yc) * b + yc * t;
    };

    const double qMul = 0.55 + 1.15 * fc;
    const double dbMul = 0.45 + 0.85 * fc;

    CavityTargets c{};
    c.hz[0] = std::clamp(bilerpLog(kCavityBL.f1, kCavityBR.f1, kCavityTL.f1, kCavityTR.f1) * scale, 60.0,
                         kTractMaxCutoffRatio * osRate);
    c.hz[1] = std::clamp(bilerpLog(kCavityBL.f2, kCavityBR.f2, kCavityTL.f2, kCavityTR.f2) * scale, 90.0,
                         kTractMaxCutoffRatio * osRate);
    c.hz[2] = std::clamp(bilerpLog(kCavityBL.fLp, kCavityBR.fLp, kCavityTL.fLp, kCavityTR.fLp) * scale, 140.0,
                         kTractMaxCutoffRatio * osRate);

    const double q1 = bilerpLin(kCavityBL.q1, kCavityBR.q1, kCavityTL.q1, kCavityTR.q1) * qMul;
    const double q2 = bilerpLin(kCavityBL.q2, kCavityBR.q2, kCavityTL.q2, kCavityTR.q2) * qMul;
    const double qLp = bilerpLin(kCavityBL.qLp, kCavityBR.qLp, kCavityTL.qLp, kCavityTR.qLp) * (0.75 + 0.65 * fc);
    const double db1 = bilerpLin(kCavityBL.db1, kCavityBR.db1, kCavityTL.db1, kCavityTR.db1) * dbMul;
    const double db2 = bilerpLin(kCavityBL.db2, kCavityBR.db2, kCavityTL.db2, kCavityTR.db2) * dbMul;

    c.k[0] = 1.0 / std::max(q1, 0.5);
    c.k[1] = 1.0 / std::max(q2, 0.5);
    c.k[2] = 1.0 / std::max(qLp, 0.55);
    for (std::size_t i = 0; i < kCavityStages; ++i)
        c.g[i] = hba::dsp::SvfCoefs::prewarp(c.hz[i], osRate);
    c.bellMix[0] = hba::dsp::dbToGain(db1) - 1.0;
    c.bellMix[1] = hba::dsp::dbToGain(db2) - 1.0;
    c.gain = 1.0 / (1.0 + 0.18 * fc);
    return c;
}

inline std::complex<double> cavityResponseAt(const CavityTargets& c, double hz, double osRate) noexcept {
    using C = std::complex<double>;
    const double tanF = std::tan(hba::dsp::kPi * std::clamp(hz, 0.0, 0.499 * osRate) / osRate);
    const C one{1.0, 0.0};
    C h{c.gain, 0.0};
    for (std::size_t i = 0; i < 2; ++i) {
        const C s{0.0, tanF / std::max(c.g[i], 1.0e-7)};
        h *= one + c.bellMix[i] * (c.k[i] * s) / (s * s + c.k[i] * s + one);
    }
    const C sLp{0.0, tanF / std::max(c.g[2], 1.0e-7)};
    h *= one / (sLp * sLp + c.k[2] * sLp + one);
    return h;
}

// Unified small-signal transfer law for the Tract page & PictureTruthTests.
struct VocalTractLaw {
    VocalTractMode mode = VocalTractMode::tube;
    double amount = 0.0;
    double osRate = 192000.0;
    // Tube state
    TubeReflections r{};
    double delaySamples = 9.6;
    double wallLoss = 0.985;
    double rLip = -0.76;
    double invDc = 1.0;
    // Formant / Cavity state
    FormantCascadeTargets cascade{};
    CavityTargets cavity{};

    static VocalTractLaw make(VocalTractMode mode, double x, double y, double sizeSemitones, double focus,
                              double amount, double osRate, int vowelA = 5, int vowelB = 2) noexcept {
        VocalTractLaw law;
        law.mode = mode;
        law.amount = std::clamp(amount, 0.0, 1.0);
        law.osRate = osRate;
        if (mode == VocalTractMode::tube) {
            law.r = tubeReflections(tubeAreasAt(x, y, vowelA, vowelB));
            law.delaySamples = tubeSectionDelaySamples(sizeSemitones, osRate);
            law.wallLoss = tubeWallLoss(focus);
            law.rLip = tubeLipReflection(focus);
            const double dc = klDcGain(law.r, law.wallLoss, kTubeGlottisReflection, law.rLip);
            law.invDc = 1.0 / std::max(std::abs(dc), 1.0e-4);
        } else if (mode == VocalTractMode::formant) {
            law.cascade = formantCascadeTargets(x, y, sizeSemitones, focus, osRate, vowelA, vowelB);
        } else {
            law.cavity = cavityTargets(x, y, sizeSemitones, focus, osRate, vowelA, vowelB);
        }
        return law;
    }

    std::complex<double> wetAt(double hz) const noexcept {
        switch (mode) {
        case VocalTractMode::tube:
            return klResponseAt(r, delaySamples, wallLoss, kTubeGlottisReflection, rLip, invDc, hz, osRate);
        case VocalTractMode::formant:
            return formantCascadeResponseAt(cascade, hz, osRate);
        case VocalTractMode::cavity:
            return cavityResponseAt(cavity, hz, osRate);
        }
        return {1.0, 0.0};
    }

    std::complex<double> responseAt(double hz) const noexcept {
        if (amount <= 1.0e-5)
            return {1.0, 0.0};
        return (1.0 - amount) + amount * wetAt(hz);
    }

    double responseDbAt(double hz) const noexcept {
        return 20.0 * std::log10(std::max(std::abs(responseAt(hz)), 1.0e-12));
    }
};

} // namespace tf
