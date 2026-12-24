// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tg/manifold.h"

#include <hba/dsp/crossover.h>

namespace tg::manifold {

namespace {
using Complex = std::complex<double>;

// The bilinear (TPT) stages' frequency variable: s = j tan(pi f / fs) / g, which reads an analogue prototype
// exactly as the digital filter plays (hba::dsp::response::bilinearRatio).
Complex sAt(double hz, double g, double sampleRate) {
    const double w = std::tan(hba::dsp::kPi * std::clamp(hz / sampleRate, 0.0, 0.4999999));
    return {0.0, w / std::max(g, 1.0e-12)};
}
Complex svfLow(const hba::dsp::SvfCoefs& c, double hz, double sampleRate) {
    const Complex s = sAt(hz, c.g, sampleRate);
    return 1.0 / (s * s + c.k * s + 1.0);
}
Complex svfBand(const hba::dsp::SvfCoefs& c, double hz, double sampleRate) {
    const Complex s = sAt(hz, c.g, sampleRate);
    return c.k * s / (s * s + c.k * s + 1.0);
}
Complex svfHigh(const hba::dsp::SvfCoefs& c, double hz, double sampleRate) {
    const Complex s = sAt(hz, c.g, sampleRate);
    return s * s / (s * s + c.k * s + 1.0);
}
// One sample's delay at `hz`.
Complex zInv(double hz, double sampleRate) { return std::polar(1.0, -hba::dsp::kTwoPi * hz / sampleRate); }
// A forward response A inside a loop that feeds the output back, one sample late, subtracted at `fb`.
Complex withFeedback(Complex a, double fb, double hz, double sampleRate) {
    return a / (1.0 + fb * zInv(hz, sampleRate) * a);
}
} // namespace

MorphEval chordPitches(const Params& played, const SceneMatrix& matrix, double rootMidi,
                       double morph) noexcept HBA_NONBLOCKING {
    const bool mobius = modeOf(played) == Mode::mobius;
    return evaluateMorphPitches(matrix, rootMidi, played.choice(ParamId::rootKey), played.choice(ParamId::scale), morph,
                                std::clamp(static_cast<double>(played[ParamId::gravity]), 0.0, 1.0),
                                static_cast<GravityMode>(played.choice(ParamId::gravityMode)),
                                std::clamp(static_cast<double>(played[ParamId::stagger]), 0.0, 1.0),
                                static_cast<StaggerOrder>(played.choice(ParamId::staggerOrder)),
                                played.flag(ParamId::anchorSub), mobius);
}

std::array<double, kVoiceCount> spiralVoicePitches(const Params& played, double rootMidi,
                                                   double spiralPos) noexcept HBA_NONBLOCKING {
    const SpiralChord chord = spiralChordForStack(played.choice(ParamId::spiralStack));
    const auto dir = static_cast<SpiralDir>(played.choice(ParamId::spiralDir));
    double step = dir == SpiralDir::pendulum ? spiralPos : hba::dsp::frac(spiralPos);
    if (dir == SpiralDir::fall && step == 0.0)
        step = 1.0;
    const double ratio = ratioSemitones(played);
    std::array<double, kVoiceCount> out{};
    for (int v = 0; v < kVoiceCount; ++v) {
        const int ci = std::min(v, chord.count - 1);
        out[static_cast<std::size_t>(v)] = rootMidi + chord.intervals[static_cast<std::size_t>(ci)] + step * ratio;
    }
    return out;
}

int linesAt(const Params& played, const SceneMatrix& matrix, const Position& at, double sampleRate,
            std::array<Line, kMaxLines>& out) noexcept {
    const double sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const double maxHz = kMaxHzOfRate * sr;
    const double bellHz =
        std::clamp(static_cast<double>(played[ParamId::bellCenter]), static_cast<double>(spec(ParamId::bellCenter).min),
                   static_cast<double>(spec(ParamId::bellCenter).max));
    const double width = static_cast<double>(played[ParamId::bellWidth]);
    int n = 0;
    const auto push = [&](const Line& line) {
        if (n < kMaxLines)
            out[static_cast<std::size_t>(n++)] = line;
    };

    switch (modeOf(played)) {
    case Mode::spiral: {
        const double ratio = ratioSemitones(played);
        const SpiralBank bank = spiralBank(at.rootMidi, at.spiralPos, ratio, std::log2(bellHz), width);
        const SpiralChord chord = spiralChordForStack(played.choice(ParamId::spiralStack));
        const double chordNorm = 1.0 / std::sqrt(static_cast<double>(chord.count));
        for (int v = 0; v < chord.count; ++v) {
            const auto vi = static_cast<std::size_t>(v);
            const double interval = chord.intervals[vi];
            const double chordRatio = std::exp2(interval / 12.0);
            for (int k = 0; k < kOctaveCount; ++k) {
                const auto ki = static_cast<std::size_t>(k);
                Line line;
                line.hz = std::clamp(bank.hz[ki] * chordRatio, kSpiralMinHz, maxHz);
                line.midi = bank.midi[ki] + interval;
                line.voice = v;
                line.partial = k;
                const double bell = bank.bell[ki] * bank.rmsNorm;
                line.level = bell > 1e-5 ? bell * kSpiralBodyLevel * chordNorm : 0.0;
                if (v == 0) {
                    const double sub = subAnchorWeightAtMidi(bank.midi[ki] + interval, line.hz) *
                                       subBoundaryGuard(bank.u[ki], static_cast<double>(kOctaveCount));
                    line.sub = sub > 1e-5 ? sub * kSpiralSubLevel : 0.0;
                }
                if (line.level > 0.0 || line.sub > 0.0)
                    push(line);
            }
        }
        break;
    }
    case Mode::copedent: {
        const MorphEval eval = chordPitches(played, matrix, at.rootMidi, at.morph);
        for (int v = 0; v < kVoiceCount; ++v) {
            Line line;
            line.midi = eval.pitches[static_cast<std::size_t>(v)];
            line.hz = std::clamp(hba::dsp::midiToHz(line.midi), kVoiceMinHz, maxHz);
            line.level = (v == 0 ? kCopedentRootGain : kCopedentVoiceGain) * kCopedentLevel;
            line.sub = v == 0 ? kCopedentSubLevel : 0.0;
            line.voice = v;
            line.partial = 0;
            push(line);
        }
        break;
    }
    case Mode::mobius: {
        const MorphEval eval = chordPitches(played, matrix, at.rootMidi, at.morph);
        const double floorMidi = mobiusFloorMidi(at.rootMidi);
        const double centre = mobiusBellCentre(bellHz, floorMidi);
        const double cycleShift = 12.0 * static_cast<double>(at.mobiusCycle);
        for (int v = 0; v < kVoiceCount; ++v) {
            const double pitch = eval.pitches[static_cast<std::size_t>(v)] + cycleShift;
            for (int c = 0; c < kMobiusCopies; ++c) {
                const double rel = pitch - floorMidi + static_cast<double>(c) * 12.0;
                const double wrapped = hba::dsp::frac(rel / kMobiusSpanSemi) * kMobiusSpanSemi;
                const double uOct = wrapped / 12.0;
                Line line;
                line.midi = floorMidi + wrapped;
                line.hz = std::clamp(hba::dsp::midiToHz(line.midi), kVoiceMinHz, maxHz);
                line.voice = v;
                line.partial = c;
                const double bell = bellWeight(uOct, static_cast<double>(kMobiusCopies), centre, width);
                line.level = bell > 1e-5 ? bell * kMobiusBodyLevel : 0.0;
                if (v == 0) {
                    const double sub =
                        subAnchorWeight(line.hz) * subBoundaryGuard(uOct, static_cast<double>(kMobiusCopies));
                    line.sub = sub > 1e-5 ? sub * kMobiusSubLevel : 0.0;
                }
                if (line.level > 0.0 || line.sub > 0.0)
                    push(line);
            }
        }
        break;
    }
    }

    double loudest = 0.0;
    for (int i = 0; i < n; ++i)
        loudest = std::max(loudest, out[static_cast<std::size_t>(i)].level);
    for (int i = 0; i < n; ++i) {
        auto& line = out[static_cast<std::size_t>(i)];
        line.gain = loudest > 0.0 ? line.level / loudest : 0.0;
    }
    return n;
}

int linesAt(const Params& played, const SceneMatrix& matrix, double rootMidi, double barPhase, double sampleRate,
            std::array<Line, kMaxLines>& out) noexcept {
    return linesAt(played, matrix, positionAt(played, rootMidi, barPhase), sampleRate, out);
}

double bellGain(const Params& played, double hz, double rootMidi) noexcept {
    if (!(hz > 0.0))
        return 0.0;
    const double bellHz =
        std::clamp(static_cast<double>(played[ParamId::bellCenter]), static_cast<double>(spec(ParamId::bellCenter).min),
                   static_cast<double>(spec(ParamId::bellCenter).max));
    const double width = static_cast<double>(played[ParamId::bellWidth]);
    switch (modeOf(played)) {
    case Mode::spiral: {
        const double ratio = ratioSemitones(played);
        const double floorMidi = spiralFloorMidi(rootMidi);
        const double octaveShift = std::clamp((rootMidi - (24.0 + floorMidi)) / 12.0, -2.0, 2.5);
        const double centre = bellCentreSteps(effectiveBellLog2(std::log2(bellHz), octaveShift), floorMidi, ratio);
        const double u = 12.0 * std::log2(hz / hba::dsp::midiToHz(floorMidi)) / ratio;
        if (u < 0.0 || u > static_cast<double>(kOctaveCount))
            return 0.0;
        return bellWeight(u, static_cast<double>(kOctaveCount), centre, width);
    }
    case Mode::mobius: {
        const double floorMidi = mobiusFloorMidi(rootMidi);
        const double u = std::log2(hz / hba::dsp::midiToHz(floorMidi));
        if (u < 0.0 || u > static_cast<double>(kMobiusCopies))
            return 0.0;
        return bellWeight(u, static_cast<double>(kMobiusCopies), mobiusBellCentre(bellHz, floorMidi), width);
    }
    case Mode::copedent:
        break;
    }
    return 1.0;
}

double driveTransfer(const Params& played, double x) noexcept {
    const DriveStage s = driveStage(played.choice(ParamId::driveModel), static_cast<double>(played[ParamId::drive]));
    if (!s.active)
        return x;
    const double shaped = hba::dsp::evalShaper(s.model, s.gain * x) - hba::dsp::evalShaper(s.model, 0.0);
    return x + s.wet * (shaped * kDriveMakeup - x);
}

std::complex<double> filterResponse(const FilterCoefs& c, double hz, double sampleRate) noexcept {
    const double sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    switch (c.mode) {
    case FilterMode::lp12:
        return svfLow(c.c1, hz, sr);
    case FilterMode::lp24: {
        const Complex h = svfLow(c.c1, hz, sr);
        return h * h;
    }
    case FilterMode::bandpass:
        return kBandpassGain * svfBand(c.c1, hz, sr);
    case FilterMode::neuroNotch:
        return 1.0 - kNotchCut * svfBand(c.c1, hz, sr) + kNotchLift * svfBand(c.c2, hz, sr);
    case FilterMode::postPole1: {
        // Four TPT one-poles under the ladder's feedback k, its input scaled by the drive and the resonance's
        // compensation (hba::dsp::TptPostPole1Ladder, read linear).
        const double g = std::clamp(c.g, 1.0e-5, 20.0);
        const double r = std::clamp(c.res, 0.0, 1.0);
        const double k = 4.65 * r * (0.62 + 0.38 * r);
        const Complex p = 1.0 / (1.0 + sAt(hz, g, sr));
        const Complex p4 = p * p * p * p;
        return c.ladderDrive * (1.0 + 0.32 * r) * p4 / (1.0 + k * p4);
    }
    case FilterMode::stagger5: {
        // Five bands summed with alternating sign, the first band's low-pass state and the input as a body, the
        // output fed back one sample late (hba::dsp::StaggeredFilter5, read linear). The first band's integrator
        // state is 2 LP / (1 + z^-1) of its input.
        constexpr std::array<double, 5> kWeights{0.72, -0.58, 0.92, -0.64, 0.52};
        Complex sum = 0.0;
        for (std::size_t i = 0; i < kWeights.size(); ++i)
            sum += kWeights[i] * svfBand(c.stagger.stages[i], hz, sr);
        const Complex state = 2.0 * svfLow(c.stagger.stages[0], hz, sr) / (1.0 + zInv(hz, sr));
        const Complex forward = 0.78 * sum + 0.35 * state + 0.25;
        return withFeedback(forward, c.stagger.fb, hz, sr);
    }
    case FilterMode::variSlope: {
        // A TPT one-pole and three cascaded SVF low-passes, crossfaded by the slope, the output fed back one sample
        // late (hba::dsp::VariSlopeFilter, low-pass, read linear).
        const Complex onePole = 1.0 / (1.0 + sAt(hz, c.vari.G / std::max(1.0e-12, 1.0 - c.vari.G), sr));
        const Complex p2 = svfLow(c.vari.c1, hz, sr);
        const Complex p4 = p2 * svfLow(c.vari.c2, hz, sr);
        const Complex p6 = p4 * svfLow(c.vari.c3, hz, sr);
        const double seg = std::clamp(c.slope, 0.0, 1.0) * 3.0;
        Complex forward;
        if (seg < 1.0)
            forward = onePole + seg * (p2 - onePole);
        else if (seg < 2.0)
            forward = p2 + (seg - 1.0) * (p4 - p2);
        else
            forward = p4 + (seg - 2.0) * (p6 - p4);
        return withFeedback(forward, c.vari.fb, hz, sr);
    }
    case FilterMode::freqShift:
        break;
    }
    return {1.0, 0.0};
}

std::complex<double> filterResponse(const Params& played, double hz, double sampleRate) noexcept {
    return filterResponse(filterCoefs(played, sampleRate > 1000.0 ? sampleRate : 48000.0), hz, sampleRate);
}

Crossover crossoverResponse(const hba::dsp::SvfCoefs& c, double hz, double sampleRate) noexcept {
    const double sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const Complex lo = svfLow(c, hz, sr);
    const Complex hi = svfHigh(c, hz, sr);
    return {lo * lo, hi * hi};
}

Crossover crossoverResponse(const Params& played, double hz, double sampleRate) noexcept {
    const double sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    return crossoverResponse(hba::dsp::butterworth(static_cast<double>(played[ParamId::subCutoff]), sr), hz, sr);
}

} // namespace tg::manifold
