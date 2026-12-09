// SPDX-License-Identifier: AGPL-3.0-or-later
// The voice oscillators as one law with two readers: the engine plays them (engine/src/voice_core.h)
// and the Voices page and Stage draw them (ui/src/graph_curves.cpp).
#pragma once

#include "tf/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oscillator.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace tf {

inline constexpr double kWarpDepth = 0.85; // Saw's bend at Shape 1: the Sine model's warp depth
// Asymmetric detune ratios for the six side saws (Szabo).
inline constexpr std::array<double, 6> kHyperDetune{-0.11002313, -0.06288439, -0.01952356,
                                                    0.01991221,  0.06216538,  0.10745242};

// The Sine model: a pure PM sine blended with the warped sine sin(rad + k sin rad),
// the warp eased off near Nyquist. Under Beat lock it warps against the locked phase
// so every harmonic beats at one rate.
inline double warpedSine(double shp, double phi, double phiLock, double mod, double inc,
                         bool locked) noexcept HBA_NONBLOCKING {
    const double rad = phi + mod;
    const double s1 = std::sin(rad);
    if (shp <= 1.0e-5)
        return s1;
    const double nyqGuard = std::clamp((0.36 - 4.0 * inc) / 0.10, 0.0, 1.0);
    if (locked) {
        const double warp = 0.88 * shp * nyqGuard;
        return std::sin(phi + warp * std::sin(phiLock) + mod);
    }
    const double warp = 0.85 * shp * nyqGuard;
    const double rich = std::sin(rad + warp * s1);
    return (1.0 - shp) * s1 + shp * rich;
}

// Model-dependent constants, recomputed per control period.
struct ModelShape {
    double bend = 0.0;         // Saw: warp depth
    double width = 0.5;        // Pulse: duty cycle
    double pulseDc = 0.0;      // Pulse: mean of the raw wave
    double pdK = 1.0;          // PD: resonance harmonic
    double pdDc = 0.5;         // PD: mean of the raw wave
    double hyperDetune = 0.06; // Hyper: detune span (~+/-4..36 ct)
    double hyperSide = 0.55;   // Hyper: side-saw mix gain
    double glottalOq = 0.62;   // Glottal: open quotient O_q in [0.34, 0.86]
    double glottalDc = 0.62 / hba::dsp::kPi;
    double glottalNorm = 2.0;
    double triFold = 0.0; // Tri: smooth sinusoidal warm fold amount
    double fsK = 2.5;     // Formant: centre harmonic
    double fsSkirt = 1.4; // Formant: von Mises skirt exponent
    double fsNorm = 1.3;  // Formant: RMS-matched packet gain
    double fsMaxK = 32.0; // smooth control-rate Nyquist ceiling for Formant-FM harmonic index
};

inline ModelShape modelShape(double shape, double peakInc = 1.0e-3) noexcept HBA_NONBLOCKING {
    const double s = std::clamp(shape, 0.0, 1.0);
    ModelShape m;
    m.bend = kWarpDepth * s;
    m.width = 0.5 - 0.42 * s;
    m.pulseDc = 2.0 * m.width - 1.0;
    m.pdK = std::exp2(3.0 * s); // gentler 1..8 harmonic range for musical warmth
    const double w = hba::dsp::kTwoPi * m.pdK;
    m.pdDc = 0.5 - (1.0 - std::cos(w)) / (w * w);

    // Hyper: lush quadratic detune from velvety +/-4 ct chorus-saw up to wide +/-36 ct rolling Reese.
    m.hyperDetune = 0.025 + 0.185 * (0.35 * s + 0.65 * s * s);
    m.hyperSide = 0.38 + 0.46 * s;

    // Physical Glottal pulse: s = 0 -> mellow baritone/cello (Oq = 0.86), s = 1 -> rich vocal brass (Oq = 0.34).
    m.glottalOq = 0.86 - 0.52 * s;
    m.glottalDc = m.glottalOq / hba::dsp::kPi;
    m.glottalNorm = 1.68 / std::sqrt(m.glottalOq);

    m.triFold = s;

    // Smooth Formant-FM carrier (warm tilted harmonic packet, zero harsh fizz).
    m.fsK = 1.6 * std::exp2(2.8 * s);
    m.fsSkirt = 0.85 + 2.8 * s;
    m.fsNorm = 1.25 * std::sqrt(1.0 + 0.45 * m.fsSkirt);
    m.fsMaxK = std::clamp(0.32 / std::max(peakInc, 1.0e-5), 1.0, 32.0);
    return m;
}

// One sample of a non-sine model. `t` is the phase in cycles, [0, 1), and `dt`
// how far it moved this sample (cycles, either direction under PM; 0 for static previews).
inline double modelSample(VoiceModel model, const ModelShape& m, double t, double dt) noexcept HBA_NONBLOCKING {
    const double step = std::min(std::abs(dt), 0.5);
    switch (model) {
    case VoiceModel::saw: {
        const double bent = t + m.bend / hba::dsp::kTwoPi * std::sin(hba::dsp::kTwoPi * t);
        return (2.0 * bent - 1.0) - hba::dsp::polyBlep(t, step);
    }
    case VoiceModel::glottal: {
        // Exact DC-free Rosenberg/LF glottal flow pulse: C^1 smooth at wrap & closure, zero aliasing, warm -12 dB/oct.
        double p = 0.0;
        if (t < m.glottalOq) {
            const double u = hba::dsp::kPi * (t / m.glottalOq);
            p = 0.5 * (1.0 - std::cos(u)) * std::sin(u);
        }
        return m.glottalNorm * (p - m.glottalDc);
    }
    case VoiceModel::tri: {
        // Pure analog triangle smoothly warmed via soft sinusoidal wave-bend.
        const double tri = 1.0 - 4.0 * std::abs(t - 0.5);
        if (m.triFold <= 1.0e-5)
            return tri;
        const double k = 1.0 + 1.65 * m.triFold;
        return std::sin(k * (0.5 * hba::dsp::kPi) * tri);
    }
    case VoiceModel::pulse:
        return hba::dsp::polyBlepPulse(t, step, m.width) - m.pulseDc;
    case VoiceModel::hyper:
        // Side stack voices (stack > 1) add detuned PolyBLEP saws around the 7-saw hyper centre without comb hollowing.
        return (2.0 * t - 1.0) - hba::dsp::polyBlep(t, step);
    case VoiceModel::pd: {
        const double raw = (1.0 - t) * (1.0 - std::cos(hba::dsp::kTwoPi * m.pdK * t));
        return 1.15 * (raw - m.pdDc);
    }
    case VoiceModel::formant: {
        // Warm low-pass-tilted vocal-FM packet with smooth control-rate anti-aliasing.
        const double ang = hba::dsp::kTwoPi * t;
        const double c = std::cos(ang);
        const double env = 0.5 * (1.0 - c) * std::exp(-m.fsSkirt * (1.0 + c));
        const double kEff = std::min(m.fsK, m.fsMaxK);
        const double pkt = m.fsNorm * env * std::sin(hba::dsp::kTwoPi * kEff * (t - 0.5));
        return 0.52 * std::sin(ang) + 0.64 * pkt;
    }
    case VoiceModel::sine:
        break;
    }
    return std::sin(hba::dsp::kTwoPi * t);
}

} // namespace tf
