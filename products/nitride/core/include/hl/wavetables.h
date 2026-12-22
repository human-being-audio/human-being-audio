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
inline constexpr int kWtMips = 8;       // Octave mip levels: mip 0 = up to 128 harmonics, mip 7 = fundamental only
inline constexpr int kWtSamples = 1024; // Power-of-two wavetable length: reads mask their index

struct WavetableMip {
    std::array<float, kWtSamples> data{};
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

// Apply Oscillator A phase-domain modifiers before table lookup (PhaseBend, HardSync), to a phase already in [0, 1):
// the oscillator loop wraps its phase once a sample.
inline double applyOscPhaseModWrapped(OscModMode mode, double p, double warp) noexcept HBA_NONBLOCKING {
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

inline double applyOscPhaseMod(OscModMode mode, double phase01, double warp) noexcept HBA_NONBLOCKING {
    return applyOscPhaseModWrapped(mode, wrapPhase01(phase01), warp);
}

// Read one band-limited sample from a wavetable with 4-point cubic Hermite sample interpolation & smooth frame blend,
// at a phase already in [0, 1]. Anything else, a NaN included, reads the table's start.
inline double readWavetableWrapped(const WavetableBank& bank, int tableIdx, double pos01, double phase01,
                                   int mip) noexcept HBA_NONBLOCKING {
    const auto ti = static_cast<std::size_t>(std::clamp(tableIdx, 0, kWavetableCount - 1));
    const auto mi = static_cast<std::size_t>(std::clamp(mip, 0, kWtMips - 1));
    const double fPos = std::clamp(pos01, 0.0, 1.0) * static_cast<double>(kWtFrames - 1);
    const int f0 = std::clamp(static_cast<int>(fPos), 0, kWtFrames - 1);
    const int f1 = std::min(f0 + 1, kWtFrames - 1);
    const double fFrac = fPos - static_cast<double>(f0);

    constexpr std::size_t kMask = static_cast<std::size_t>(kWtSamples - 1);
    double idxF = phase01 * static_cast<double>(kWtSamples);
    if (!(idxF >= 0.0 && idxF <= static_cast<double>(kWtSamples)))
        idxF = 0.0;
    const auto whole = static_cast<std::size_t>(idxF);
    const auto i0 = whole & kMask;
    const auto im1 = (i0 - 1u) & kMask;
    const auto ip1 = (i0 + 1u) & kMask;
    const auto ip2 = (i0 + 2u) & kMask;
    const double t = idxF - static_cast<double>(whole);

    auto hermite = [im1, i0, ip1, ip2, t](const std::array<float, kWtSamples>& d) noexcept -> double {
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

inline double readWavetable(const WavetableBank& bank, int tableIdx, double pos01, double phase01,
                            int mip) noexcept HBA_NONBLOCKING {
    return readWavetableWrapped(bank, tableIdx, pos01, wrapPhase01(phase01), mip);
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

// PolyBLEP residual for clean band-limited Saw and Pulse on Oscillator B.
inline double polyBlep(double t, double dt) noexcept HBA_NONBLOCKING {
    if (dt <= 1.0e-9)
        return 0.0;
    if (t < dt) {
        const double x = t / dt;
        return x + x - x * x - 1.0;
    }
    if (t > 1.0 - dt) {
        const double x = (t - 1.0) / dt;
        return x * x + x + x + 1.0;
    }
    return 0.0;
}

// Osc B's last two samples: its feedback reads their mean.
struct OscBMemory {
    double prev1 = 0.0;
    double prev2 = 0.0;
};

// Up to this much feedback Osc B plays its shape alone.
inline constexpr double kOscBFeedbackFloor = 1.0e-4;

// Whether Osc B feeds back its own last samples. Saw and Pulse bend their phase instead.
inline bool oscBReadsItself(OscBShape shape, double fbAmt) noexcept HBA_NONBLOCKING {
    return fbAmt > kOscBFeedbackFloor && shape != OscBShape::saw && shape != OscBShape::pulse;
}

// One sample of Oscillator B's shape at a phase in [0, 1), `inc` cycles a sample.
inline double oscBSample(OscBMemory& memory, OscBShape shape, double phase01, double inc,
                         double fbAmt) noexcept HBA_NONBLOCKING {
    constexpr double kTwoPiLoc = 6.28318530717958647692;
    const double fbAvg = 0.5 * (memory.prev1 + memory.prev2);
    // Per-shape self-PM scaling stays strictly below chaotic bifurcation across all 8 shapes.
    double p = phase01;
    if (oscBReadsItself(shape, fbAmt)) {
        const double gain = (shape == OscBShape::formant) ? 0.075 : 0.20;
        p = wrapPhase01(phase01 + gain * fbAmt * fbAvg);
    } else if (fbAmt > kOscBFeedbackFloor) {
        p = oscBEdgeFeedbackPhase(phase01, fbAmt);
    }
    const double th = kTwoPiLoc * p;
    double out = 0.0;
    switch (shape) {
    case OscBShape::sine:
        out = std::sin(th);
        break;
    case OscBShape::tri:
        out = 1.0 - 4.0 * std::abs(p - 0.5);
        break;
    case OscBShape::saw:
        out = (2.0 * p - 1.0) - polyBlep(p, inc);
        break;
    case OscBShape::pulse:
        out = (p < 0.5 ? 1.0 : -1.0) + polyBlep(p, inc) - polyBlep(wrapPhase01(p + 0.5), inc);
        out *= 0.88;
        break;
    case OscBShape::softBell:
        out = 0.68 * std::sin(th) + 0.28 * std::sin(2.0 * th) + 0.14 * std::sin(3.0 * th);
        break;
    case OscBShape::formant: {
        const double win = 0.5 - 0.5 * std::cos(th);
        out = win * std::sin(3.0 * th);
        break;
    }
    case OscBShape::super3:
        out = 0.52 * std::sin(th) + 0.30 * std::sin(2.0 * th + 0.4) + 0.22 * std::sin(3.0 * th + 1.1);
        break;
    case OscBShape::feedback: {
        const double s1 = std::sin(th + 0.48 * fbAvg);
        out = std::sin(th + (0.65 + 0.40 * fbAmt) * s1);
        break;
    }
    case OscBShape::count:
    default:
        out = std::sin(th);
        break;
    }
    memory.prev2 = memory.prev1;
    memory.prev1 = out;
    return out;
}

// A settled Osc B that reads itself, by shape, feedback and increment. The delay in its feedback leaves its cycle a
// mean that is not zero and grows with its pitch, and linear FM would play that mean as a change of Osc A's pitch.
struct OscBSettled {
    static constexpr int kFeedbacks = 17;
    static constexpr int kOctaves = 11;
    static constexpr int kPerOctave = 2;
    static constexpr int kIncs = kOctaves * kPerOctave + 1;
    static constexpr double kMaxInc = 0.45; // as high as a voice plays Osc B
    static constexpr double kMinInc = kMaxInc / (1 << kOctaves);
    using Grid =
        std::array<std::array<std::array<float, kIncs>, kFeedbacks>, static_cast<std::size_t>(OscBShape::count)>;

    Grid mean{};   // over a cycle
    Grid memory{}; // what the feedback reads as a cycle begins

    static double feedbackAt(int i) { return static_cast<double>(i) / (kFeedbacks - 1); }
    static double incAt(int i) { return kMinInc * std::exp2(static_cast<double>(i) / kPerOctave); }

    static double read(const Grid& grid, OscBShape shape, double fbAmt, double inc) noexcept HBA_NONBLOCKING {
        const double x = std::log2(std::clamp(inc, kMinInc, kMaxInc) / kMinInc) * kPerOctave;
        const double y = std::clamp(fbAmt, 0.0, 1.0) * (kFeedbacks - 1);
        const int i = std::min(static_cast<int>(x), kIncs - 2);
        const int f = std::min(static_cast<int>(y), kFeedbacks - 2);
        const double fx = x - i;
        const double fy = y - f;
        const auto& rows = grid[static_cast<std::size_t>(shape)];
        const auto along = [fx, i](const std::array<float, kIncs>& row) noexcept -> double {
            const auto at = static_cast<std::size_t>(i);
            return (1.0 - fx) * static_cast<double>(row[at]) + fx * static_cast<double>(row[at + 1]);
        };
        return (1.0 - fy) * along(rows[static_cast<std::size_t>(f)]) +
               fy * along(rows[static_cast<std::size_t>(f + 1)]);
    }
};

// Singleton immutable table, measured once off the audio thread.
const OscBSettled& oscBSettled();

// A running Osc B: what its feedback reads, and its mean over a cycle.
struct OscBState {
    OscBMemory memory;
    bool started = false;
    bool centred = false; // whether the fields below follow a mean
    double sum = 0.0;     // the cycle so far
    double span = 0.0;    // how much of a cycle that is
    double tableMean = 0.0;
    double residual = 0.0; // what the cycles measured beyond the table
    double follow = 1.0;   // how much of the next measure the residual takes
    double mean = 0.0;
};

struct OscBSample {
    double heard = 0.0;
    double fm = 0.0; // the same less its mean, so linear FM leaves Osc A's pitch alone
};

// One sample of a running Oscillator B. The voices play this and the pictures draw it.
//
// The mean is held for a whole cycle, since one that moved within the cycle would shift Osc A's phase as it settled.
// The table is right from a note's first cycle, and each cycle played corrects it by the measure of itself.
inline OscBSample tickOscB(OscBState& state, const OscBSettled& settled, OscBShape shape, double phase01, double inc,
                           double fbAmt) noexcept HBA_NONBLOCKING {
    const bool readsItself = oscBReadsItself(shape, fbAmt);
    // From an empty memory the first cycle would take another path than every later one, with another mean.
    if (readsItself && !state.started)
        state.memory.prev1 = state.memory.prev2 = OscBSettled::read(settled.memory, shape, fbAmt, inc);
    state.started = true;
    const double heard = oscBSample(state.memory, shape, phase01, inc, fbAmt);
    if (!readsItself) {
        state.centred = false;
        return {heard, heard};
    }
    if (!state.centred) {
        state.centred = true;
        state.sum = state.span = state.residual = 0.0;
        state.follow = 1.0;
        state.mean = state.tableMean = OscBSettled::read(settled.mean, shape, fbAmt, inc);
    }
    double share = inc;
    if (phase01 < inc) {
        // The cycle ended within this sample: each side of the wrap takes its part.
        const double before = inc - phase01;
        const double tableMean = OscBSettled::read(settled.mean, shape, fbAmt, inc);
        if (state.span + before > 1.0 - 1.0e-6) {
            const double measured = (state.sum + before * heard) / (state.span + before);
            state.residual += state.follow * (measured - 0.5 * (state.tableMean + tableMean) - state.residual);
            // The average of every cycle so far, then of about the last four: what the first ones leave uncorrected
            // stays as a shift of Osc A against Osc B for the rest of the note.
            state.follow = std::max(0.25, state.follow / (1.0 + state.follow));
        }
        state.tableMean = tableMean;
        state.mean = tableMean + state.residual;
        state.sum = state.span = 0.0;
        share = phase01;
    }
    state.sum += share * heard;
    state.span += share;
    return {heard, heard - state.mean};
}

// Linear FM: Osc B moves Osc A's frequency by up to this many times itself, through zero and back.
inline constexpr double kLinearFmIndex = 3.5;

// What Osc A's phase increment is multiplied by for one sample of Osc B.
inline double linearFmFactor(double fmAmt, double oscB) noexcept HBA_NONBLOCKING {
    return 1.0 + kLinearFmIndex * fmAmt * oscB;
}

// The mip Osc A reads under FM, whose sidebands reach above its own harmonics.
inline int oscAMipForFm(double incA, double fmAmt) noexcept HBA_NONBLOCKING {
    return wavetableMipForInc(incA * (1.0 + 2.0 * fmAmt));
}

// Balanced ring modulation of Osc A by Osc B.
inline double ringModulate(double oscA, double oscB, double ringAmt) noexcept HBA_NONBLOCKING {
    return oscA * (1.0 - ringAmt) + (oscA * oscB) * (1.15 * ringAmt);
}

// The oscillator pictures are a note of this many samples a cycle of Osc A, from its first sample: the first voice's
// first strand, where both oscillators start at phase 0.
inline constexpr int kOscPictureSteps = 1024;

// One cycle of Oscillator A under Osc B's FM and ring, Osc B at `ratio` times Osc A's pitch, by the voices' own
// recurrence.
template <std::size_t N>
inline void sampleOscDisplayWave(std::array<float, N>& out, int tableIdx, double pos01, OscModMode modMode, double warp,
                                 OscBShape oscBShape, double fmAmt, double ringAmt, double ratio,
                                 double oscBFeedback = 0.0) {
    static_assert(kOscPictureSteps % N == 0, "the picture reads every (kOscPictureSteps / N)th sample");
    constexpr int kStride = kOscPictureSteps / static_cast<int>(N);
    const auto& bank = wavetableBank();
    const double incA = 1.0 / static_cast<double>(kOscPictureSteps);
    const double incB = std::min(incA * std::max(ratio, 0.0), 0.45);
    const int mip = oscAMipForFm(incA, fmAmt);
    const auto& settled = oscBSettled();
    OscBState oscBState;
    double phaseA = 0.0;
    double phaseB = 0.0;
    for (int step = 0; step < kOscPictureSteps; ++step) {
        phaseB = wrapPhase01(phaseB + incB);
        const auto oscB = tickOscB(oscBState, settled, oscBShape, phaseB, incB, oscBFeedback);
        phaseA = wrapPhase01(phaseA + incA * linearFmFactor(fmAmt, oscB.fm));
        if (step % kStride != 0)
            continue;
        const double modP = applyOscPhaseModWrapped(modMode, phaseA, warp);
        double oscA = readWavetableWrapped(bank, tableIdx, pos01, modP, mip);
        oscA = applyOscAmpMod(modMode, oscA, modP, warp);
        if (ringAmt > 1.0e-4)
            oscA = ringModulate(oscA, oscB.heard, ringAmt);
        out[static_cast<std::size_t>(step / kStride)] = static_cast<float>(std::clamp(oscA, -1.15, 1.15));
    }
}

// Oscillator B over that same cycle of Osc A.
template <std::size_t N>
inline void sampleOscBDisplayWave(std::array<float, N>& out, OscBShape shape, double ratio, double feedback) {
    static_assert(kOscPictureSteps % N == 0, "the picture reads every (kOscPictureSteps / N)th sample");
    constexpr int kStride = kOscPictureSteps / static_cast<int>(N);
    const double incB = std::min(std::max(ratio, 0.0) / static_cast<double>(kOscPictureSteps), 0.45);
    const auto& settled = oscBSettled();
    OscBState oscBState;
    double phaseB = 0.0;
    for (int step = 0; step < kOscPictureSteps; ++step) {
        phaseB = wrapPhase01(phaseB + incB);
        const auto oscB = tickOscB(oscBState, settled, shape, phaseB, incB, feedback);
        if (step % kStride == 0)
            out[static_cast<std::size_t>(step / kStride)] = static_cast<float>(oscB.heard);
    }
}

} // namespace hl
