// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Band-limited 32x16 mip-mapped wavetable bank & hardware-inspired oscillator modifiers shared by Engine and UI.
#pragma once

#include "hl/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hl {

inline constexpr int kWtFrames = 16;
inline constexpr int kWtMips = 8;      // Octave mip levels: mip 0 = up to 128 harmonics, mip 7 = fundamental only
inline constexpr int kWtSamples = 256; // Power-of-two wavetable length (+1 wrap guard)

struct WavetableMip {
    std::array<float, kWtSamples + 1> data{};
};

struct WavetableFrame {
    std::array<WavetableMip, kWtMips> mips{};
};

struct Wavetable {
    std::array<WavetableFrame, kWtFrames> frames{};
};

struct WavetableBank {
    std::array<Wavetable, kWavetableCount> tables{};
};

// Singleton immutable band-limited wavetable bank initialized once off the audio thread.
const WavetableBank& wavetableBank();

// Choose mip index from phase increment (freq / sampleRate) so upper partials never alias past Nyquist.
inline int wavetableMipForInc(double phaseInc) noexcept HBA_NONBLOCKING {
    const double inc = std::abs(phaseInc);
    // Max safe harmonic H = 0.45 / inc; mip m holds up to 128 >> m harmonics.
    if (inc <= 0.45 / 128.0)
        return 0;
    if (inc <= 0.45 / 64.0)
        return 1;
    if (inc <= 0.45 / 32.0)
        return 2;
    if (inc <= 0.45 / 16.0)
        return 3;
    if (inc <= 0.45 / 8.0)
        return 4;
    if (inc <= 0.45 / 4.0)
        return 5;
    if (inc <= 0.45 / 2.0)
        return 6;
    return 7;
}

// Wrap phase cleanly into [0, 1) even under negative thru-zero FM excursions or non-finite input.
inline double wrapPhase01(double p) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(p))
        return 0.0;
    p -= std::floor(p);
    return (p >= 1.0 || p < 0.0) ? 0.0 : p;
}

// Apply Oscillator A phase-domain modifiers before table lookup (PhaseBend, HardSync).
inline double applyOscPhaseMod(OscModMode mode, double phase01, double warp) noexcept HBA_NONBLOCKING {
    const double p = wrapPhase01(phase01);
    const double w = std::clamp(warp, -1.0, 1.0);
    if (mode == OscModMode::phaseBend) {
        const double pivot = std::clamp(0.5 + 0.44 * w, 0.06, 0.94);
        return (p < pivot) ? (0.5 * p / pivot) : (0.5 + 0.5 * (p - pivot) / (1.0 - pivot));
    }
    if (mode == OscModMode::hardSync) {
        const double ratio = 1.0 + 3.0 * std::abs(w);
        return wrapPhase01(p * ratio);
    }
    return p;
}

// Read one band-limited sample from a wavetable with 4-point cubic Hermite sample interpolation & smooth frame blend.
inline double readWavetable(const WavetableBank& bank, int tableIdx, double pos01, double phase01,
                            int mip) noexcept HBA_NONBLOCKING {
    const auto ti = static_cast<std::size_t>(std::clamp(tableIdx, 0, kWavetableCount - 1));
    const auto mi = static_cast<std::size_t>(std::clamp(mip, 0, kWtMips - 1));
    const double fPos = std::clamp(pos01, 0.0, 1.0) * static_cast<double>(kWtFrames - 1);
    const int f0 = std::clamp(static_cast<int>(fPos), 0, kWtFrames - 1);
    const int f1 = std::min(f0 + 1, kWtFrames - 1);
    const double fFrac = fPos - static_cast<double>(f0);

    constexpr std::size_t kMask = static_cast<std::size_t>(kWtSamples - 1);
    const double idxF = wrapPhase01(phase01) * static_cast<double>(kWtSamples);
    const auto i0 = static_cast<std::size_t>(idxF) & kMask;
    const auto im1 = (i0 - 1u) & kMask;
    const auto ip1 = (i0 + 1u) & kMask;
    const auto ip2 = (i0 + 2u) & kMask;
    const double t = idxF - std::floor(idxF);

    auto hermite = [im1, i0, ip1, ip2, t](const std::array<float, kWtSamples + 1>& d) noexcept -> double {
        const double ym1 = static_cast<double>(d[im1]);
        const double y0 = static_cast<double>(d[i0]);
        const double y1 = static_cast<double>(d[ip1]);
        const double y2 = static_cast<double>(d[ip2]);
        const double c1 = 0.5 * (y1 - ym1);
        const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
        const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
        return ((c3 * t + c2) * t + c1) * t + y0;
    };

    const double v0 = hermite(bank.tables[ti].frames[static_cast<std::size_t>(f0)].mips[mi].data);
    if (f0 == f1 || fFrac <= 1.0e-6)
        return v0;
    const double v1 = hermite(bank.tables[ti].frames[static_cast<std::size_t>(f1)].mips[mi].data);
    return v0 + fFrac * (v1 - v0);
}

// Apply Oscillator A amplitude-domain hardware modifiers after table lookup (WaveWrap, SpectralTilt, EdgeXOR).
inline double applyOscAmpMod(OscModMode mode, double sample, double phase01, double warp) noexcept HBA_NONBLOCKING {
    const double w = std::clamp(warp, -1.0, 1.0);
    if (std::abs(w) <= 1.0e-5)
        return sample;
    switch (mode) {
    case OscModMode::waveWrap: {
        // Smooth periodic sine-wrap multiplier inspired by classic digital modular WaveWrapper.
        const double gain = 1.0 + 3.0 * std::abs(w);
        const double wrapped = std::sin(1.57079632679489661923 * sample * gain);
        const double mix = std::min(1.0, std::abs(w) * 1.6);
        return sample * (1.0 - mix) + wrapped * mix;
    }
    case OscModMode::spectralTilt: {
        // Smooth asymmetric even/odd harmonic bias via Chebyshev T2/T3 injection.
        const double s2 = 2.0 * sample * sample - 1.0;
        const double s3 = sample * (4.0 * sample * sample - 3.0);
        const double blend = (w >= 0.0) ? (0.45 * w * s3) : (0.45 * (-w) * (s2 * 0.5));
        return std::tanh((sample + blend) * 1.15) * 0.92;
    }
    case OscModMode::edgeXor: {
        // Controlled cross-phase digital edge modulation: smooth sinusoidal bit-flip harmonics without harsh static.
        const double edge = std::sin(6.28318530717958647692 * phase01 * (2.0 + 4.0 * std::abs(w)));
        const double xored = sample * (1.0 - 0.65 * std::abs(w)) + (sample * edge) * (0.85 * w);
        return std::clamp(xored, -1.2, 1.2);
    }
    case OscModMode::clean:
    case OscModMode::phaseBend:
    case OscModMode::hardSync:
    case OscModMode::count:
    default:
        return sample;
    }
}

// Osc B's Saw and Pulse bend their own phase with a smooth sine, which keeps the PolyBLEP edges monotonic. The engine
// and the picture both read the shape at this phase.
inline double oscBEdgeFeedbackPhase(double phase01, double feedback) noexcept HBA_NONBLOCKING {
    const double th = 6.28318530717958647692 * phase01;
    return wrapPhase01(phase01 + 0.16 * feedback * std::sin(th + 0.55 * feedback * std::sin(th)));
}

// Evaluate Oscillator B waveform cleanly at normalized phase01 (used by the UI preview).
inline double evalOscBShape(OscBShape shape, double phase01, double feedback = 0.0) noexcept HBA_NONBLOCKING {
    constexpr double kTwoPiLoc = 6.28318530717958647692;
    const double fb = std::clamp(feedback, 0.0, 1.0);
    auto rawEval = [fb](OscBShape sh, double ph) noexcept -> double {
        const double th = kTwoPiLoc * ph;
        switch (sh) {
        case OscBShape::sine:
            return std::sin(th);
        case OscBShape::tri:
            return 1.0 - 4.0 * std::abs(ph - 0.5);
        case OscBShape::saw:
            return 2.0 * ph - 1.0;
        case OscBShape::pulse:
            return ph < 0.5 ? 0.88 : -0.88;
        case OscBShape::softBell:
            return 0.68 * std::sin(th) + 0.28 * std::sin(2.0 * th) + 0.14 * std::sin(3.0 * th);
        case OscBShape::formant: {
            const double win = 0.5 - 0.5 * std::cos(th);
            return win * std::sin(3.0 * th);
        }
        case OscBShape::super3:
            return 0.52 * std::sin(th) + 0.30 * std::sin(th * 2.0 + 0.4) + 0.22 * std::sin(th * 3.0 + 1.1);
        case OscBShape::feedback: {
            const double s1 = std::sin(th + 0.48 * std::sin(th));
            return std::sin(th + (0.65 + 0.40 * fb) * s1);
        }
        case OscBShape::count:
        default:
            return std::sin(th);
        }
    };

    double p = wrapPhase01(phase01);
    if (fb > 1.0e-4) {
        if (shape == OscBShape::saw || shape == OscBShape::pulse) {
            p = oscBEdgeFeedbackPhase(phase01, fb);
        } else {
            // Formant has 3x steeper phase derivative; scale self-PM to remain strictly below bifurcation.
            const double gain = (shape == OscBShape::formant) ? 0.075 : 0.20;
            const double y1 = rawEval(shape, p);
            const double y2 = rawEval(shape, wrapPhase01(phase01 + gain * fb * y1));
            p = wrapPhase01(phase01 + gain * fb * 0.5 * (y1 + y2));
        }
    }
    return rawEval(shape, p);
}

// Sample a single display cycle of Oscillator A + Thru-Zero FM from Oscillator B for the UI prism and OSC page.
template <std::size_t N>
inline void sampleOscDisplayWave(std::array<float, N>& out, int tableIdx, double pos01, OscModMode modMode, double warp,
                                 OscBShape oscBShape, double fmAmt, double ringAmt, double ratioMult,
                                 double oscBFeedback = 0.0) {
    const auto& bank = wavetableBank();
    const double ratio = std::clamp(ratioMult, 0.25, 8.0);
    for (std::size_t i = 0; i < N; ++i) {
        const double baseP = static_cast<double>(i) / static_cast<double>(N);
        const double bVal = evalOscBShape(oscBShape, baseP * ratio, oscBFeedback);
        const double fmP = wrapPhase01(baseP + 0.36 * fmAmt * bVal);
        const double modP = applyOscPhaseMod(modMode, fmP, warp);
        double aVal = readWavetable(bank, tableIdx, pos01, modP, 1);
        aVal = applyOscAmpMod(modMode, aVal, modP, warp);
        if (ringAmt > 1.0e-4)
            aVal = aVal * (1.0 - ringAmt) + (aVal * bVal) * ringAmt;
        out[i] = static_cast<float>(std::clamp(aVal, -1.15, 1.15));
    }
}

} // namespace hl
