// SPDX-License-Identifier: AGPL-3.0-or-later
// Band-limited 16x16 mip-mapped wavetable bank & hardware-inspired oscillator modifiers shared by Engine and UI.
#pragma once

#include "hl/nonblocking.h"
#include "hl/params.h"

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
inline int wavetableMipForInc(double phaseInc) noexcept HL_NONBLOCKING {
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

// Wrap phase cleanly into [0, 1) even under negative thru-zero FM excursions.
inline double wrapPhase01(double p) noexcept HL_NONBLOCKING {
    p -= std::floor(p);
    return (p >= 1.0 || p < 0.0) ? 0.0 : p;
}

// Apply Oscillator A phase-domain modifiers before table lookup (PhaseBend, HardSync).
inline double applyOscPhaseMod(OscModMode mode, double phase01, double warp) noexcept HL_NONBLOCKING {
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

// Read one band-limited sample from a wavetable with smooth frame + sample linear interpolation.
inline double readWavetable(const WavetableBank& bank, int tableIdx, double pos01, double phase01,
                            int mip) noexcept HL_NONBLOCKING {
    const auto ti = static_cast<std::size_t>(std::clamp(tableIdx, 0, kWavetableCount - 1));
    const auto mi = static_cast<std::size_t>(std::clamp(mip, 0, kWtMips - 1));
    const double fPos = std::clamp(pos01, 0.0, 1.0) * static_cast<double>(kWtFrames - 1);
    const int f0 = std::clamp(static_cast<int>(fPos), 0, kWtFrames - 1);
    const int f1 = std::min(f0 + 1, kWtFrames - 1);
    const double fFrac = fPos - static_cast<double>(f0);

    const double idxF = wrapPhase01(phase01) * static_cast<double>(kWtSamples);
    const auto i0 = static_cast<std::size_t>(idxF) & static_cast<std::size_t>(kWtSamples - 1);
    const double sFrac = idxF - std::floor(idxF);

    const auto& d0 = bank.tables[ti].frames[static_cast<std::size_t>(f0)].mips[mi].data;
    const double v0 = static_cast<double>(d0[i0]) + sFrac * static_cast<double>(d0[i0 + 1] - d0[i0]);
    if (f0 == f1 || fFrac <= 1.0e-6)
        return v0;
    const auto& d1 = bank.tables[ti].frames[static_cast<std::size_t>(f1)].mips[mi].data;
    const double v1 = static_cast<double>(d1[i0]) + sFrac * static_cast<double>(d1[i0 + 1] - d1[i0]);
    return v0 + fFrac * (v1 - v0);
}

// Apply Oscillator A amplitude-domain hardware modifiers after table lookup (WaveWrap, SpectralTilt, EdgeXOR).
inline double applyOscAmpMod(OscModMode mode, double sample, double phase01, double warp) noexcept HL_NONBLOCKING {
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

// Evaluate Oscillator B waveform cleanly at normalized phase01 (used by both Engine and UI preview).
inline double evalOscBShape(OscBShape shape, double phase01, double feedback = 0.0) noexcept HL_NONBLOCKING {
    const double p = wrapPhase01(phase01 + 0.22 * feedback);
    const double th = 6.28318530717958647692 * p;
    switch (shape) {
    case OscBShape::sine:
        return std::sin(th);
    case OscBShape::tri:
        return 1.0 - 4.0 * std::abs(p - 0.5);
    case OscBShape::saw: {
        // Soft-edged 16-harmonic additive saw approximation for display; engine uses PolyBLEP for audio.
        return 2.0 * p - 1.0;
    }
    case OscBShape::pulse:
        return p < 0.5 ? 0.9 : -0.9;
    case OscBShape::softBell:
        return 0.68 * std::sin(th) + 0.28 * std::sin(2.0 * th) + 0.14 * std::sin(3.0 * th);
    case OscBShape::formant: {
        const double win = 0.5 - 0.5 * std::cos(th);
        return win * std::sin(3.0 * th);
    }
    case OscBShape::super3:
        return 0.55 * std::sin(th) + 0.30 * std::sin(th * 2.0 + 0.4) + 0.20 * std::sin(th * 3.0 + 1.1);
    case OscBShape::feedback: {
        const double s1 = std::sin(th);
        return std::sin(th + 1.15 * s1);
    }
    case OscBShape::count:
    default:
        return std::sin(th);
    }
}

// Sample a single display cycle of Oscillator A + Thru-Zero FM from Oscillator B for the UI prism and OSC page.
template <std::size_t N>
inline void sampleOscDisplayWave(std::array<float, N>& out, int tableIdx, double pos01, OscModMode modMode, double warp,
                                 OscBShape oscBShape, double fmAmt, double ringAmt, double ratioMult) {
    const auto& bank = wavetableBank();
    const double ratio = std::clamp(ratioMult, 0.25, 8.0);
    for (std::size_t i = 0; i < N; ++i) {
        const double baseP = static_cast<double>(i) / static_cast<double>(N);
        const double bVal = evalOscBShape(oscBShape, baseP * ratio);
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
