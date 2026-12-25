// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Torus Glide plays, as formulas: the pitch manifold (Spiral's partial bank under its bell, Copedent's five
// voices, Mobius' wrapped copies), the Risset gate, the loop's length, the filter's response, the shaper's
// transfer, the crossover, the oscillators, the envelope, Space's halo and Sub Warmth. One table, two readers: the
// engine renders with these functions (the inline ones run on its audio thread) and the editor draws with them, so a
// picture is the sound.
//
// Every function takes parameters AS PLAYED (TelemetrySnapshot::played: the routes and the pad applied). Where a
// value depends on the engine's state rather than the parameters, it is an argument:
// - `rootMidi`: the root as played: the held key with glide and pitch bend (TelemetrySnapshot::rootMidi); with no
//   key held the root glides to C2 + Root Key (36 + rootKey).
// - Positions on the loop (Position): the engine's are in TelemetrySnapshot (barPhase, spiralPos, morphPos). At
//   rest, positionAt() gives them from the transport's position in loops, with no pad offsets.
// - Copedent's and Mobius' voices are drawn at steady state: the scene chord the morph position reaches, with
//   gravity and stagger applied (evaluateMorphPitches), not the 2.2 ms pitch smoothing that follows it, nor a key
//   switch's 55 ms morph glide (the engine reports morphPos while one plays).
#pragma once

#include "tg/chord_matrix.h"
#include "tg/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oscillator.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace tg::manifold {

inline double loopBeats(const Params& played) noexcept HBA_NONBLOCKING {
    return kLoopBarBeats[static_cast<std::size_t>(played.choice(ParamId::loopBars))];
}
// One loop in seconds at `bpm` (held to the engine's kMinBpm..kMaxBpm).
inline double loopSeconds(const Params& played, double bpm) noexcept HBA_NONBLOCKING {
    return loopBeats(played) * 60.0 / std::clamp(bpm, kMinBpm, kMaxBpm);
}
// The spiral's pitch ratio per cycle, in semitones.
inline double ratioSemitones(const Params& played) noexcept HBA_NONBLOCKING {
    return kSpiralRatioSemitones[static_cast<std::size_t>(played.choice(ParamId::spiralRatio))];
}
inline Mode modeOf(const Params& played) noexcept HBA_NONBLOCKING {
    return static_cast<Mode>(played.choice(ParamId::mode));
}

struct Position {
    double rootMidi = 41.0;
    double barPhase = 0.0;  // 0..1 of the loop (Spiral's, with the pad's offset): what the Risset gate reads
    double spiralPos = 0.0; // Spiral: the bank's position in ratio steps, unwrapped (Rise counts up, Fall down)
    double morph = 0.0;     // Copedent and Mobius: the position through the scenes, 0..1 (`played` Morph is held to
                            // 0..1 for Copedent; Möbius' is an offset round the torus and may pass 0 or 1)
    int mobiusCycle = 0;    // Mobius: whole turns round the torus (each one an octave up)
};

// The engine's positions for `loopCycles` (the transport's position in loops: ppq / loopBeats + Phase Offset, from
// the note when Note Retrig is on). The pad's Spiral and Mobius worlds speed the cycle up, stop it or reverse it;
// what they have added so far is `spiralOffset` (Spiral and the bar phase) and `mobiusOffset` (Mobius). At rest: the
// loop's phase alone, no offsets (Mobius' whole turns then drop out, which leaves the same set of lines).
inline Position positionAt(const Params& played, double rootMidi, double loopCycles, double spiralOffset = 0.0,
                           double mobiusOffset = 0.0) noexcept HBA_NONBLOCKING {
    Position p;
    p.rootMidi = rootMidi;
    const auto dir = static_cast<SpiralDir>(played.choice(ParamId::spiralDir));
    const double spiralCycles = loopCycles + spiralOffset;
    p.barPhase = hba::dsp::frac(spiralCycles);
    if (dir == SpiralDir::rise)
        p.spiralPos = spiralCycles;
    else if (dir == SpiralDir::fall)
        p.spiralPos = -spiralCycles;
    else
        p.spiralPos = 0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * p.barPhase);
    const double morph = static_cast<double>(played[ParamId::morph]);
    if (modeOf(played) == Mode::mobius) {
        const double turns = played.flag(ParamId::morphAuto) ? loopCycles + mobiusOffset + morph : morph + mobiusOffset;
        const double signedTurns = dir == SpiralDir::fall ? -turns : turns;
        p.morph = hba::dsp::frac(signedTurns);
        p.mobiusCycle = static_cast<int>(std::floor(signedTurns));
    } else {
        p.morph = std::clamp(morph, 0.0, 1.0);
    }
    return p;
}

// Spiral's partial bank, in closed forms: no pow or log per sample.

inline constexpr double kLog2BellMinHz = 6.022367813028454;        // log2(65)
inline constexpr double kLog2BellMaxHz = 12.228818690495881;       // log2(4800)
inline constexpr double kLog2A4Hz = 8.78135971352466;              // log2(440)
inline constexpr double kLog2A4OverSubCentre = 3.0809199953835673; // log2(440 / 52)

// log2 of the bell centre the Spiral bank plays: Bell Center (as log2 Hz) moved 0.75 octave per octave of the
// root's shift from octave 2, held to 65..4800 Hz. Direct form: log2(clamp(bellHz * 2^(0.75 octaveShift), 65, 4800)).
inline double effectiveBellLog2(double bellLog2, double octaveShift) noexcept HBA_NONBLOCKING {
    return std::clamp(bellLog2 + 0.75 * octaveShift, kLog2BellMinHz, kLog2BellMaxHz);
}
// That bell centre in spiral ratio steps above the bank's floor note.
// Direct form: clamp(12 log2(effHz / max(12, midiToHz(floorMidi))) / ratioSemi, 0.75, 6.25); the floor note is
// never below MIDI 12 (16.35 Hz), so the max() never acts.
inline double bellCentreSteps(double effBellLog2, double floorMidi, double ratioSemi) noexcept HBA_NONBLOCKING {
    const double floorLog2 = (floorMidi - 69.0) / 12.0 + kLog2A4Hz;
    return std::clamp(12.0 * (effBellLog2 - floorLog2) / ratioSemi, 0.75, 6.25);
}
// The Sub-Anchor floor's weight for a partial at `midi`, sounding at `hz` (the same pitch, clamped to the
// oscillators' range): a Gaussian in octaves about 52 Hz (sigma 0.44 octave), 0 outside 18..180 Hz.
// Direct form: exp(-0.5 (log2(hz / 52) / 0.44)^2) inside 18..180 Hz, else 0.
inline double subAnchorWeightAtMidi(double midi, double hz) noexcept HBA_NONBLOCKING {
    if (hz < 18.0 || hz > 180.0)
        return 0.0;
    const double logDist = (midi - 69.0) / 12.0 + kLog2A4OverSubCentre;
    return std::exp(-0.5 * (logDist / 0.44) * (logDist / 0.44));
}
inline double subAnchorWeight(double hz) noexcept HBA_NONBLOCKING {
    if (hz < 18.0 || hz > 180.0)
        return 0.0;
    const double logDist = std::log2(hz / 52.0);
    return std::exp(-0.5 * (logDist / 0.44) * (logDist / 0.44));
}

// The bell over a bank `span` steps wide at position `u` (0..span): a Gaussian about `centre` (sigma
// 0.65 + 2.25 width steps, width held to 0.15..1) times sin^2(pi u / span), which is exactly zero at both ends so a
// partial enters and leaves the bank silent.
inline double bellWeight(double u, double span, double centre, double width) noexcept HBA_NONBLOCKING {
    const double edgeNorm = std::clamp(u / span, 0.0, 1.0);
    const double boundary = std::sin(hba::dsp::kPi * edgeNorm);
    const double sigma = 0.65 + std::clamp(width, 0.15, 1.0) * 2.25;
    const double dist = (u - centre) / sigma;
    return boundary * boundary * std::exp(-0.5 * dist * dist);
}
// The sub's guard at a bank's ends: sin^2 fades over 0.48 step at each end, so a sub partial wraps in and out
// silently.
inline double subBoundaryGuard(double u, double span) noexcept HBA_NONBLOCKING {
    constexpr double kFadeOct = 0.48;
    const double lo = std::clamp(u / kFadeOct, 0.0, 1.0);
    const double hi = std::clamp((span - u) / kFadeOct, 0.0, 1.0);
    const double sLo = std::sin(0.5 * hba::dsp::kPi * lo);
    const double sHi = std::sin(0.5 * hba::dsp::kPi * hi);
    return (sLo * sLo) * (sHi * sHi);
}

// The Risset accelerando gate's pulse (0..1) at bar phase p: a 4x and an 8x pulse train on an exponentially warped
// bar, crossfaded with equal power. The 8x train is the 4x one's double angle (cos 2x = 2 cos^2 x - 1), and the
// crossfade weights sin^2(pi (p + 1) / 2) and sin^2(pi p / 2) sum to one.
inline double rissetPulse(double p) noexcept HBA_NONBLOCKING {
    constexpr double kInvLn2 = 1.4426950408889634;
    const double warp = (std::exp2(p) - 1.0) * kInvLn2;
    const double c4 = std::cos(hba::dsp::kTwoPi * 4.0 * warp);
    const double pulseA = 0.5 + 0.5 * c4;
    const double pulseB = c4 * c4;
    const double s = std::sin(0.5 * hba::dsp::kPi * p);
    const double weightB = s * s;
    return (1.0 - weightB) * pulseA + weightB * pulseB;
}
// The gate's gain over the bar, from its amount (0..1): 1 at 0; at full, 0.12..1 with the pulse. Below 0.5% the
// engine leaves the gate open.
inline double rissetGateGain(double amount, double barPhase) noexcept HBA_NONBLOCKING {
    if (!(amount > 0.005))
        return 1.0;
    return (1.0 - amount) + amount * (0.12 + 0.88 * rissetPulse(hba::dsp::frac(barPhase)));
}
inline double rissetGate(const Params& played, double barPhase) noexcept HBA_NONBLOCKING {
    return rissetGateGain(static_cast<double>(played[ParamId::rissetGate]), barPhase);
}

// The pitch class the bank is built on (the root's, 0..12) and its floor note (12 + that: 16..31 Hz).
inline double spiralFloorMidi(double rootMidi) noexcept HBA_NONBLOCKING {
    const double pc = std::fmod(rootMidi, 12.0);
    return 12.0 + (pc < 0.0 ? pc + 12.0 : pc);
}

// One sample's partial bank, from the root, the spiral's position, the ratio, Bell Center (log2 Hz) and Bell Width
// (as played). Partial k sits frac((k + spiralPos) / 7) * 7 steps above the floor note.
struct SpiralBank {
    std::array<double, kOctaveCount> u{};    // steps above the floor, 0..7
    std::array<double, kOctaveCount> midi{}; // the partial's pitch on the root voice
    std::array<double, kOctaveCount> hz{};   // unclamped
    std::array<double, kOctaveCount> bell{}; // the bell's weight, 0..1
    double rmsNorm = 1.0;                    // 1 / sqrt(max(0.35, sum of bell^2)): holds the bank's level
    double effBellLog2 = 8.32;
    double centreSteps = 3.0;
    double floorMidi = 24.0;
};
inline SpiralBank spiralBank(double rootMidi, double spiralPos, double ratioSemi, double bellLog2,
                             double bellWidth) noexcept HBA_NONBLOCKING {
    SpiralBank b;
    b.floorMidi = spiralFloorMidi(rootMidi);
    const double octaveShift = std::clamp((rootMidi - (24.0 + b.floorMidi)) / 12.0, -2.0, 2.5);
    b.effBellLog2 = effectiveBellLog2(bellLog2, octaveShift);
    b.centreSteps = bellCentreSteps(b.effBellLog2, b.floorMidi, ratioSemi);
    double bellPow = 0.0;
    for (int k = 0; k < kOctaveCount; ++k) {
        const auto ki = static_cast<std::size_t>(k);
        const double u =
            hba::dsp::frac((static_cast<double>(k) + spiralPos) / static_cast<double>(kOctaveCount)) * kOctaveCount;
        b.u[ki] = u;
        b.midi[ki] = b.floorMidi + u * ratioSemi;
        b.hz[ki] = hba::dsp::midiToHz(b.midi[ki]);
        b.bell[ki] = bellWeight(u, static_cast<double>(kOctaveCount), b.centreSteps, bellWidth);
        bellPow += b.bell[ki] * b.bell[ki];
    }
    b.rmsNorm = 1.0 / std::sqrt(std::max(0.35, bellPow));
    return b;
}

// Spiral's body level per partial of each chord voice (times its bell and rmsNorm), and the Sub-Anchor's level.
inline constexpr double kSpiralBodyLevel = 0.34;
inline constexpr double kSpiralSubLevel = 0.62;
// The lowest and highest an oscillator plays: Spiral 16 Hz, Copedent and Mobius 20 Hz, all below 0.44 x the rate.
inline constexpr double kSpiralMinHz = 16.0;
inline constexpr double kVoiceMinHz = 20.0;
inline constexpr double kMaxHzOfRate = 0.44;

inline constexpr int kMobiusCopies = 4;
inline constexpr double kMobiusSpanSemi = 48.0; // four octaves
inline constexpr double kMobiusBodyLevel = 0.20;
inline constexpr double kMobiusSubLevel = 0.52;
// Mobius' copies wrap within four octaves above an octave below the root (MIDI 20..48).
inline double mobiusFloorMidi(double rootMidi) noexcept HBA_NONBLOCKING {
    return std::clamp(rootMidi - 12.0, 20.0, 48.0);
}
// Bell Center in octaves above that floor, held to 0.7..3.3.
inline double mobiusBellCentreLog2(double bellLog2, double floorMidi) noexcept HBA_NONBLOCKING {
    const double floorLog2 = (floorMidi - 69.0) / 12.0 + kLog2A4Hz;
    return std::clamp(bellLog2 - floorLog2, 0.7, 3.3);
}
inline double mobiusBellCentre(double bellHz, double floorMidi) noexcept HBA_NONBLOCKING {
    return mobiusBellCentreLog2(std::log2(bellHz), floorMidi);
}

inline constexpr double kCopedentLevel = 0.30;
inline constexpr double kCopedentRootGain = 1.15;  // voice 1
inline constexpr double kCopedentVoiceGain = 0.92; // voices 2..5
// The share of Width the oscillator pair's difference plays at (the Spiral plays all of it).
inline constexpr double kCopedentSideShare = 0.65;
inline constexpr double kMobiusSideShare = 0.55;
inline constexpr double kCopedentSubLevel = 0.55;

// Copedent's and Mobius' five voice pitches at steady state for the scene morph `morph` (Position::morph). Mobius
// adds an octave per whole turn (Position::mobiusCycle) before its copies wrap (which leaves the set of lines the
// same).
MorphEval chordPitches(const Params& played, const SceneMatrix& matrix, double rootMidi,
                       double morph) noexcept HBA_NONBLOCKING;

// Spiral's five voice pitches (the chord voices' root partial, as MPE out and the telemetry report them): the root
// plus each voice's interval plus frac(spiralPos) of a ratio step (Pendulum's 0..1 swing as it is). At the wrap a Rise
// is at the bottom of the step and a Fall at its top.
std::array<double, kVoiceCount> spiralVoicePitches(const Params& played, double rootMidi,
                                                   double spiralPos) noexcept HBA_NONBLOCKING;

struct Line {
    double hz = 0.0;    // the frequency (each line is two oscillators detuned +-Detune/2 about it)
    double gain = 0.0;  // 0..1 re the loudest line of the body
    double level = 0.0; // the body's amplitude for this line as the oscillators sum it: its two oscillators each at
                        // this level, averaged (a detuned pair beats up to it), before the pan law (x cos or sin of
                        // the voice's pan: 0.707 centred), the crossover, the shaper, the filter, the gate and the
                        // envelope
    double sub = 0.0;   // the Sub-Anchor's amplitude at this frequency, before the crossover (0: none)
    double midi = 0.0;
    int voice = -1;   // the chord voice, 0..4
    int partial = -1; // Spiral: the bank's partial 0..6; Mobius: the copy 0..3; Copedent: 0
};
inline constexpr int kMaxLines = kVoiceCount * kOctaveCount * 4;

// Every line sounding at `at` in the current mode: Spiral's bank (7 partials x the stack's voices) under its bell,
// Copedent's five voices, Mobius' five voices x four wrapped copies. Lines the bell silences (and Spiral's chord
// voices beyond the stack) are left out. Returns how many it wrote.
int linesAt(const Params& played, const SceneMatrix& matrix, const Position& at, double sampleRate,
            std::array<Line, kMaxLines>& out) noexcept;
// The same at rest, from the root and the loop's phase (positionAt).
int linesAt(const Params& played, const SceneMatrix& matrix, double rootMidi, double barPhase, double sampleRate,
            std::array<Line, kMaxLines>& out) noexcept;

// The bell (0..1) at a frequency: Spiral's over its seven-step bank for the root voice (a chord voice's partials
// carry its root partial's weight, shifted up by its interval), Mobius' over its four octaves; Copedent has none (1).
double bellGain(const Params& played, double hz, double rootMidi) noexcept;

// The Formant timbre's first formant follows the filter: 1.6 + 0.68 per octave above 120 Hz, held to 1.6..6.2 x.
inline double formantRatio(double filterHz) noexcept HBA_NONBLOCKING {
    return std::clamp(1.6 + std::log2(std::max(120.0, filterHz) / 120.0) * 0.68, 1.6, 6.2);
}
// The Wavefold and Glass Bell timbres' fold follows Drive: 0.2 + 0.8 drive.
inline double foldAmount(double drive) noexcept HBA_NONBLOCKING { return 0.2 + std::clamp(drive, 0.0, 1.0) * 0.8; }

inline double nyquistFade(double harmonicInc) noexcept HBA_NONBLOCKING {
    return std::clamp((0.40 - harmonicInc) / 0.12, 0.0, 1.0);
}

// One oscillator sample of `kind` at `phase` (0..1) advancing `inc` cycles a sample (its frequency over the rate):
// the waveform the engine plays, band-limited the same way.
inline double timbreSample(TimbreKind kind, double phase, double inc, double formant, double fold,
                           double pw) noexcept HBA_NONBLOCKING {
    using hba::dsp::kTwoPi;
    const double fund = std::sin(kTwoPi * phase);
    switch (kind) {
    case TimbreKind::reese: {
        // PolyBLEP saw, crossfading to a sine in the highest octaves.
        const double nyq = std::clamp((0.26 - inc) / 0.18, 0.0, 1.0);
        if (nyq <= 1e-4)
            return fund;
        double saw = 2.0 * phase - 1.0;
        saw -= hba::dsp::polyBlep(phase, inc);
        return nyq * saw + (1.0 - nyq) * fund;
    }
    case TimbreKind::sine:
        return fund;
    case TimbreKind::formant: {
        const double g2 = nyquistFade(2.0 * inc);
        const double body = 0.52 * fund + 0.18 * g2 * std::sin(2.0 * kTwoPi * phase);
        const double window = 0.5 * (1.0 - std::cos(kTwoPi * phase));
        const double f1 = std::clamp(formant, 1.5, 6.2);
        const double maxH = std::max(1.0, std::min(f1, 0.34 / std::max(inc, 1e-6)));
        const double hLo = std::floor(maxH);
        const double hHi = hLo + 1.0;
        const double fracH = maxH - hLo;
        const double cLo = std::cos(kTwoPi * hLo * phase);
        const double cHi = std::cos(kTwoPi * hHi * phase);
        const double f1Fade = nyquistFade((maxH + 1.0) * inc);
        const double vocal = window * (cLo + fracH * (cHi - cLo));
        return body + 0.58 * f1Fade * vocal;
    }
    case TimbreKind::wavefold: {
        const double nyqFm = std::clamp((0.18 - inc) / 0.14, 0.0, 1.0);
        const double mod = (0.35 + fold * 1.35) * nyqFm * std::sin(kTwoPi * 2.0 * phase);
        return std::sin(kTwoPi * phase + mod);
    }
    case TimbreKind::pulse: {
        const double nyq = std::clamp((0.24 - inc) / 0.16, 0.0, 1.0);
        if (nyq <= 1e-4)
            return 0.85 * fund;
        double p = phase < pw ? 1.0 : -1.0;
        p += hba::dsp::polyBlep(phase, inc);
        p -= hba::dsp::polyBlep(hba::dsp::frac(phase + 1.0 - pw), inc);
        return 0.85 * (nyq * p + (1.0 - nyq) * fund);
    }
    case TimbreKind::glassBell: {
        const double g2 = nyquistFade(2.0 * inc);
        const double g3 = nyquistFade(3.0 * inc);
        const double g4 = nyquistFade(4.0 * inc);
        const double fm = 0.42 * fold * g3 * std::sin(3.0 * kTwoPi * phase);
        return 0.62 * fund + 0.24 * g2 * std::sin(2.0 * kTwoPi * phase + fm) +
               0.14 * g3 * std::sin(3.0 * kTwoPi * phase) + 0.08 * g4 * std::sin(4.0 * kTwoPi * phase);
    }
    case TimbreKind::superOrgan: {
        const double g2 = nyquistFade(2.0 * inc);
        const double g3 = nyquistFade(3.0 * inc);
        const double g4 = nyquistFade(4.0 * inc);
        const double g6 = nyquistFade(6.0 * inc);
        return 0.50 * fund + 0.26 * g2 * std::sin(2.0 * kTwoPi * phase) + 0.15 * g3 * std::sin(3.0 * kTwoPi * phase) +
               0.12 * g4 * std::sin(4.0 * kTwoPi * phase) + 0.07 * g6 * std::sin(6.0 * kTwoPi * phase);
    }
    }
    return 0.0;
}
// The same from played values: the timbre, its formant (Filter), fold (Drive) and Pulse Width.
inline double timbreSample(const Params& played, double phase, double inc) noexcept HBA_NONBLOCKING {
    return timbreSample(static_cast<TimbreKind>(played.choice(ParamId::timbre)), phase, inc,
                        formantRatio(static_cast<double>(played[ParamId::filterHz])),
                        foldAmount(static_cast<double>(played[ParamId::drive])),
                        static_cast<double>(played[ParamId::pulseWidth]));
}

// The one-poles' time constants (seconds) for Attack (the time to 90%) and Release (the time to -60 dB).
inline double attackTau(double attackMs) noexcept HBA_NONBLOCKING {
    return std::max(1.0e-3, attackMs * 1.0e-3 / kAttackTimeConstants);
}
inline double releaseTau(double releaseMs) noexcept HBA_NONBLOCKING {
    return std::max(8.0e-3, releaseMs * 1.0e-3 / kReleaseTimeConstants);
}
// The root's glide: a one-pole on pitch reaching 90% of the way in Key Glide (at least a 1 ms time constant).
inline double glideTau(double glideMs) noexcept HBA_NONBLOCKING {
    return std::max(1.0e-3, glideMs * 1.0e-3 / kAttackTimeConstants);
}
// How far the root's glide has come (0..1) `elapsedMs` into a glide of Key Glide `glideMs`: the glide graph's curve.
inline double glideProgress(double elapsedMs, double glideMs) noexcept HBA_NONBLOCKING {
    return 1.0 - std::exp(-std::max(0.0, elapsedMs) * 1.0e-3 / glideTau(glideMs));
}
// The envelope's shape (0..1, the note's velocity left out) `seconds` after a note that is held `heldSeconds` and
// then released, starting from silence.
inline double envelopeAt(double seconds, double attackMs, double releaseMs,
                         double heldSeconds) noexcept HBA_NONBLOCKING {
    if (!(seconds > 0.0))
        return 0.0;
    const double rise = 1.0 - std::exp(-std::min(seconds, std::max(0.0, heldSeconds)) / attackTau(attackMs));
    if (seconds <= heldSeconds)
        return rise;
    return rise * std::exp(-(seconds - heldSeconds) / releaseTau(releaseMs));
}

// Torus Glide's shaper choices as the shared ADAA2 models.
inline hba::dsp::ShaperModel shaperModel(int choice) noexcept HBA_NONBLOCKING {
    switch (std::clamp(choice, 0, 10)) {
    case 0:
        return hba::dsp::ShaperModel::tube;
    case 1:
        return hba::dsp::ShaperModel::buchla;
    case 2:
        return hba::dsp::ShaperModel::fold;
    case 3:
        return hba::dsp::ShaperModel::sine;
    case 4:
        return hba::dsp::ShaperModel::clip;
    case 5:
        return hba::dsp::ShaperModel::parabolic;
    case 6:
        return hba::dsp::ShaperModel::asymSoft;
    case 7:
        return hba::dsp::ShaperModel::asymTube;
    case 8:
        return hba::dsp::ShaperModel::wrap;
    case 9:
        return hba::dsp::ShaperModel::rectifier;
    case 10:
        return hba::dsp::ShaperModel::bounce;
    }
    return hba::dsp::ShaperModel::tube;
}

// The drive stage as the engine runs it (on the stereo body, oversampled): u = (1 + 6.5 drive) x through the
// model, less the model's value at 0, x 0.78 makeup, mixed with the dry signal at 1.25 x drive (full from 80%).
// Below 0.5% drive the stage passes the signal untouched.
struct DriveStage {
    hba::dsp::ShaperModel model = hba::dsp::ShaperModel::tube;
    double gain = 1.0;
    double wet = 0.0;
    bool active = false;
};
inline DriveStage driveStage(int modelChoice, double drive) noexcept HBA_NONBLOCKING {
    DriveStage s;
    s.model = shaperModel(modelChoice);
    s.gain = 1.0 + drive * 6.5;
    s.wet = std::clamp(drive * 1.25, 0.0, 1.0);
    s.active = drive > 0.005;
    return s;
}
inline constexpr double kDriveMakeup = 0.78;
// One (oversampled) sample through the engine's shaper: what the engine calls.
inline double driveSample(hba::dsp::MultiShaperAdaa2& shaper, const DriveStage& s, double x) noexcept HBA_NONBLOCKING {
    if (!s.active)
        return shaper.bypass(x);
    double dry = 0.0;
    const double wet = shaper.process(x, s.gain, 0.0, s.model, s.model, 1.0, dry);
    return dry + s.wet * (wet * kDriveMakeup - dry);
}
// Its static transfer: what a slow signal at `x` comes out as.
double driveTransfer(const Params& played, double x) noexcept;

// Space's halo: four feedback delay lines (mutually prime, in ms; each adds kHaloLineExtraSamples) fed back through a
// Hadamard matrix. Space and the Void world's shimmer set the feedback per pass and the share in the mix.
inline constexpr std::array<double, 4> kHaloLineMs{29.73, 37.15, 43.98, 53.27};
inline constexpr int kHaloLineExtraSamples = 40;
inline double haloFeedback(double space, double shimmer) noexcept HBA_NONBLOCKING {
    return std::clamp(0.24 + 0.48 * space + 0.10 * shimmer, 0.24, 0.80);
}
inline double haloMix(double space, double shimmer) noexcept HBA_NONBLOCKING {
    return std::pow(space, 1.25) * (0.48 + 0.20 * shimmer);
}

// Sub Warmth: a saturated copy of the sub, low-passed, faded in over warmth's first 5% so sweeping it up from zero
// cannot click.
inline constexpr double kSubWarmthGain = 0.28;
inline constexpr double kSubWarmthDrive = 2.4;
inline constexpr double kSubWarmthFadeIn = 20.0;
inline double subWarmthSaturate(double x, double warmth) noexcept HBA_NONBLOCKING {
    return warmth > 0.0 ? x + warmth * kSubWarmthGain * (std::tanh(kSubWarmthDrive * x) + 0.30 * (x * x - 0.12)) : x;
}
inline double subWarmthCutoffHz(double subCrossoverHz) noexcept HBA_NONBLOCKING {
    return std::min(280.0, subCrossoverHz * 2.6);
}

// Everything the filter stage needs for one control tick, from played Filter, Resonance, Filter Mode and Drive, at
// the base rate it runs at (it is not oversampled).
struct FilterCoefs {
    FilterMode mode = FilterMode::lp12;
    double hz = 2800.0;
    double res = 0.22;
    double q = 0.707;
    double g = 0.1;          // tan(pi fc / fs), held to fc <= 0.45 fs: the Post-P1 ladder's
    hba::dsp::SvfCoefs c1{}; // the SVF at the cutoff (LP 12, LP 24, Bandpass, Neuro Notch)
    hba::dsp::SvfCoefs c2{}; // Neuro Notch's second band, 1.85 x the cutoff
    hba::dsp::StaggeredFilter5::Coefs stagger{};
    hba::dsp::VariSlopeFilter::Coefs vari{};
    double slope = 0.18;      // VariSlope's slope (6 dB/oct at 0 .. 36 dB/oct at 1): 0.18 + 0.82 resonance
    double ladderDrive = 1.0; // Post-P1: 1 + 0.85 drive into the ladder
    double shiftHz = 0.0;     // FreqShift: the left channel's shift (the right's is opposite)
    double feedback = 0.0;    // FreqShift: 0.65 resonance
};
// Q from Resonance (0..0.94): 0.707 + 7.5 res^2.
inline double filterQ(double res) noexcept HBA_NONBLOCKING { return 0.707 + res * res * 7.5; }
// FreqShift's shift: 155 Hz per octave of Filter above 800 Hz (below it, downwards), held to +-780 Hz.
inline double filterShiftHz(double filterHz) noexcept HBA_NONBLOCKING {
    return std::clamp(std::log2(std::max(filterHz, 24.0) / 800.0) * 155.0, -780.0, 780.0);
}
// Where a line at `hz` sounds once FreqShift has moved it by `shift`: one moved past 0 Hz comes back up.
inline double shiftedHz(double hz, double shift) noexcept { return std::abs(hz + shift); }
inline FilterCoefs filterCoefs(int modeChoice, double hz, double res, double drive,
                               double sampleRate) noexcept HBA_NONBLOCKING {
    FilterCoefs c;
    c.mode = static_cast<FilterMode>(std::clamp(modeChoice, 0, kFilterModeCount - 1));
    c.hz = hz;
    c.res = res;
    c.q = filterQ(res);
    switch (c.mode) {
    case FilterMode::lp12:
    case FilterMode::lp24:
    case FilterMode::bandpass:
        c.c1 = hba::dsp::SvfCoefs::make(hz, c.q, sampleRate);
        break;
    case FilterMode::neuroNotch:
        c.c1 = hba::dsp::SvfCoefs::make(hz, c.q, sampleRate);
        c.c2 = hba::dsp::SvfCoefs::make(std::clamp(hz * 1.85, 160.0, 18000.0), std::max(0.707, c.q * 0.85), sampleRate);
        break;
    case FilterMode::postPole1:
        c.g = std::tan(hba::dsp::kPi * std::clamp(hz / sampleRate, 1.0e-4, 0.45));
        c.ladderDrive = 1.0 + 0.85 * drive;
        break;
    case FilterMode::stagger5:
        c.stagger = hba::dsp::StaggeredFilter5::Coefs::make(hz, res, sampleRate);
        break;
    case FilterMode::variSlope:
        c.slope = std::clamp(0.18 + 0.82 * res, 0.0, 1.0);
        c.vari = hba::dsp::VariSlopeFilter::Coefs::make(hz, res, sampleRate, 0);
        break;
    case FilterMode::freqShift:
        c.shiftHz = filterShiftHz(hz);
        c.feedback = res * 0.65;
        break;
    }
    return c;
}
inline FilterCoefs filterCoefs(const Params& played, double sampleRate) noexcept HBA_NONBLOCKING {
    return filterCoefs(played.choice(ParamId::filterMode), static_cast<double>(played[ParamId::filterHz]),
                       static_cast<double>(played[ParamId::filterRes]), static_cast<double>(played[ParamId::drive]),
                       sampleRate);
}
// Neuro Notch: the signal less 1.38 x the band at the cutoff, plus 0.34 x the band at 1.85 x it.
inline constexpr double kNotchCut = 1.38;
inline constexpr double kNotchLift = 0.34;
inline constexpr double kBandpassGain = 1.45;

// The filter's response at `hz` as the engine runs it at `sampleRate`, small-signal (its saturating stages read at
// their unity slope: what a quiet signal hears; a loud one drives the ladder, Stagger 5 and VariSlope into their
// limiters). Exact for the bilinear (TPT) stages: each is its analogue prototype read at
// response::bilinearRatio(hz, cutoff, sampleRate). Two modes ring on their own at high Resonance, where their loops'
// gain passes 1: VariSlope from about 72%, the Post-P1 ladder from 88%; there the response's peak marks where they
// ring, not how loud. FreqShift is not a filter (it moves every frequency by filterShiftHz, up on the left, down on
// the right): its response reads 1.
std::complex<double> filterResponse(const FilterCoefs& c, double hz, double sampleRate) noexcept;
std::complex<double> filterResponse(const Params& played, double hz, double sampleRate) noexcept;

// The LR4 crossover at Sub X-Over between the mono sub (low) and the stereo body (high), at the base rate.
struct Crossover {
    std::complex<double> low{1.0, 0.0};
    std::complex<double> high{0.0, 0.0};
};
Crossover crossoverResponse(const hba::dsp::SvfCoefs& c, double hz, double sampleRate) noexcept;
Crossover crossoverResponse(const Params& played, double hz, double sampleRate) noexcept;

} // namespace tg::manifold
