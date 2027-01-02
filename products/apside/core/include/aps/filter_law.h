// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Exact laws shared between Apside's Engine and UI displays so every drawn curve matches the DSP:
//   1. Tone filter bilinear TPT SVF response (measured against Engine::measureToneFilterBlock)
//   2. LR4 Sub-Mono crossover response (measured against hba::dsp::Lr4Split)
//   3. Jawari unilateral curved-bridge clearance gap & parabolic surface profile
#pragma once

#include "aps/params.h"

#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace aps {

inline double toneFilterQ(ToneModel model, double res01) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res01, 0.0, 1.0);
    if (model == ToneModel::lp24)
        return 0.7071067811865476 + r * r * 5.2;
    return 0.7071067811865476 + r * r * 8.5;
}

inline std::complex<double> toneFilterResponse(ToneModel model, double cutoffHz, double res01, double hz,
                                               double sampleRate) noexcept {
    if (model == ToneModel::bypass)
        return {1.0, 0.0};
    const double q = toneFilterQ(model, res01);
    const auto svf = hba::dsp::response::svfAt(hz, cutoffHz, q, sampleRate);
    switch (model) {
    case ToneModel::lp24: {
        // Two cascaded TPT SVF low-passes (stage 1 lightly damped Butterworth-scaled, stage 2 resonant).
        const auto s1 = hba::dsp::response::svfLp(hz, cutoffHz, 0.7071067811865476 + res01 * 0.45, sampleRate);
        return s1 * svf.low();
    }
    case ToneModel::lp12:
        return svf.low();
    case ToneModel::bp12:
        return svf.band();
    case ToneModel::hp12:
        return svf.high();
    case ToneModel::notch:
        return svf.notch();
    case ToneModel::bypass:
    case ToneModel::count:
    default:
        return {1.0, 0.0};
    }
}

inline double toneFilterDb(ToneModel model, double cutoffHz, double res01, double hz, double sampleRate) noexcept {
    return hba::dsp::gainToDb(std::max(std::abs(toneFilterResponse(model, cutoffHz, res01, hz, sampleRate)), 1.0e-6));
}

inline double monoCrossoverLowDb(double splitHz, double hz, double sampleRate) noexcept {
    return hba::dsp::gainToDb(std::max(std::abs(hba::dsp::response::lr4Lp(hz, splitHz, sampleRate)), 1.0e-6));
}

inline double monoCrossoverHighDb(double splitHz, double hz, double sampleRate) noexcept {
    return hba::dsp::gainToDb(std::max(std::abs(hba::dsp::response::lr4Hp(hz, splitHz, sampleRate)), 1.0e-6));
}

// Exact clearance gap formula shared by NeuralJawariFilter and the Hero Curved-Bridge Display.
inline float jawariGap(float press) noexcept HBA_NONBLOCKING {
    const float p = std::clamp(press, 0.0f, 1.0f);
    return (p <= 1.0e-4f) ? 5.0f : (0.85f - 1.18f * std::pow(p, 0.72f));
}

// Exact span duration (ms) corresponding to normalized Span [0..1] (0.45..2.50 ms).
inline float jawariSpanMs(float span01) noexcept HBA_NONBLOCKING {
    return 0.45f + 2.05f * std::clamp(span01, 0.0f, 1.0f);
}

// Exact bridge drive gain corresponding to normalized Bridge Drive [0..1] (0.65..3.20).
inline float jawariDriveGain(float drive01) noexcept HBA_NONBLOCKING {
    return 0.65f + 2.55f * std::clamp(drive01, 0.0f, 1.0f);
}

// Parabolic curved Jawari barrier profile h(x) across normalized bridge position x in [0..1],
// matching the Signorini-Newton PDE geometry that generated the distilled neural bridge.
inline float jawariBridgeSurfaceY(float press, float curve, float span01, float bPos,
                                  float xNorm) noexcept HBA_NONBLOCKING {
    const float u = std::clamp(xNorm, 0.0f, 1.0f);
    const float g = (press <= 1.0e-4f) ? 1.05f : std::clamp(jawariGap(press), -0.42f, 1.05f);
    const float slope = 0.24f + 0.62f * (1.0f - std::clamp(curve, 0.0f, 1.0f)) * (0.65f + 0.35f * span01);
    const float exponent = 1.35f + 1.45f * std::clamp(curve, 0.0f, 1.0f);
    return bPos - g - slope * std::pow(u, exponent);
}

} // namespace aps
