// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The laws Resolvent plays and its pictures draw, written once: the STFT size for a sample rate, the note sets,
// the target tones, where one partial goes (the transport law), the echo's times and the low guard. The engine
// (engine/src/mover.h) and the editor both read these, and the truth tests check the engine against them.
#pragma once

#include "cn/params.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/pitch.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace cn::law {

// The analysis window holds about 85 ms at any rate: 4096 points at 44.1 and 48 kHz, 8192 at 88.2 and 96 kHz.
// That resolves two partials a semitone apart down to about 400 Hz; a moved partial's onset still lands within a
// millisecond of where it was (Laroche & Dolson), with its pre-echo under pre-masking.
inline constexpr int kMinFft = 2048;
inline constexpr int kMaxFft = 16384;
inline int fftSizeFor(double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
    const int steps = static_cast<int>(std::lround(std::log2(sr / 48000.0)));
    return std::clamp(4096 << std::max(steps, 0) >> std::max(-steps, 0), kMinFft, kMaxFft);
}

// How far a peak must stand above the spectrum's floor around it to count as a partial: 7 dB at Focus 0 (a few
// peaks of noise pass), 9.7 dB at the default 0.4 (white noise yields almost none), 24 dB at 1 (only the strongest).
inline double focusDb(double focus) noexcept HBA_NONBLOCKING {
    const double f = std::clamp(focus, 0.0, 1.0);
    return 7.0 + 17.0 * f * f;
}

// Pitch classes of each named Notes choice, bit 0 the root (Custom's are the Custom Notes parameter's).
inline constexpr std::array<std::uint16_t, choices::kCustomNotes> kNoteSets{
    0b000000000001, // Octaves
    0b000010000001, // Fifths
    0b000010010001, // Major
    0b000010001001, // Minor
    0b000010000101, // Sus2
    0b000010100001, // Sus4
    0b100010010001, // Maj7
    0b010010001001, // Min7
    0b010010010001, // Dom7
    0b010010001101, // Min9
    0b100010010101, // Maj9
    0b101010110101, // Major Scale
    0b010110101101, // Minor Scale
    0b011010101101, // Dorian
    0b010110101011, // Phrygian
    0b101011010101, // Lydian
    0b011010110101, // Mixolydian
    0b001010010101, // Pent Major
    0b010010101001, // Pent Minor
    0b100110101101, // Harm Minor
    0b010101010101, // Whole Tone
    0b111111111111, // Chromatic
};

constexpr std::uint16_t rotateClasses(std::uint16_t classes, int root) noexcept {
    const int r = ((root % 12) + 12) % 12;
    const unsigned c = classes & 0x0fffu;
    return static_cast<std::uint16_t>(((c << r) | (c >> (12 - r))) & 0x0fffu);
}

// The pitch classes a Notes target holds: its set on its root.
constexpr std::uint16_t noteClasses(int notesChoice, int root) noexcept {
    const auto set =
        kNoteSets[static_cast<std::size_t>(std::clamp(notesChoice, 0, static_cast<int>(kNoteSets.size()) - 1))];
    return rotateClasses(set, root);
}

// A Custom Notes value as a set, bit 0 the root, which it always holds.
constexpr std::uint16_t customSet(float value) noexcept {
    const long v = value >= 0.0f && value < 4096.0f ? static_cast<long>(value + 0.5f) : 1;
    return static_cast<std::uint16_t>((static_cast<unsigned>(v) & 0x0fffu) | 1u);
}

// The set (bit 0 the root) a Notes target plays: the named choice's, or Custom's own.
inline std::uint16_t notesSet(const Params& p) noexcept HBA_NONBLOCKING {
    const int choice = p.choice(ParamId::notes);
    return choice >= choices::kCustomNotes ? customSet(p[ParamId::customNotes])
                                           : kNoteSets[static_cast<std::size_t>(std::max(choice, 0))];
}

// The Notes choice for a set on its root: the named one that holds exactly these notes, else Custom.
constexpr int notesChoiceOf(std::uint16_t set) noexcept {
    for (std::size_t i = 0; i < kNoteSets.size(); ++i)
        if (kNoteSets[i] == ((set & 0x0fffu) | 1u))
            return static_cast<int>(i);
    return choices::kCustomNotes;
}

// The fundamental a Harmonics target is built on: Root in Octave (octave choice 0 is octave 1, C1 = 32.7 Hz).
inline double harmonicsRootHz(int root, int octaveChoice) noexcept HBA_NONBLOCKING {
    return hba::dsp::midiToHz(static_cast<double>(12 * (std::clamp(octaveChoice, 0, 4) + 2) + std::clamp(root, 0, 11)));
}

// One tone of a target: where it is and how strongly it draws the partials near it.
struct Tone {
    float hz = 0.0f;
    float weight = 0.0f;
    float gain = 1.0f; // finger pressure and colour on the first pass only
};

// Enough for the harmonic series of the lowest root (C1, 32.7 Hz) all the way to 20 kHz: a series cut short pulls
// every partial above its last tone down onto it.
inline constexpr int kMaxTones = 640;
inline constexpr float kLowestToneHz = 25.0f;

// Ascending by frequency: the mover and Stack search them.
struct Tones {
    std::array<Tone, kMaxTones> tone{};
    int count = 0;

    void add(float hz, float weight) noexcept HBA_NONBLOCKING {
        if (count < kMaxTones && weight > 0.0f)
            tone[static_cast<std::size_t>(count++)] = {hz, weight};
    }
};

// Every tone of the pitch classes from kLowestToneHz to topHz, ascending, the root's a little stronger. `bendSt`
// moves them all (a held note's pitch bend).
inline void noteTones(std::uint16_t classes, int rootClass, double topHz, double bendSt,
                      Tones& out) noexcept HBA_NONBLOCKING {
    out.count = 0;
    if ((classes & 0x0fffu) == 0)
        return;
    for (int midi = 12; midi <= 135; ++midi) {
        const int pc = midi % 12;
        if ((classes & (1u << static_cast<unsigned>(pc))) == 0)
            continue;
        const double hz = hba::dsp::midiToHz(static_cast<double>(midi) + bendSt);
        if (hz < kLowestToneHz)
            continue;
        if (hz > topHz)
            break;
        out.add(static_cast<float>(hz), pc == ((rootClass % 12) + 12) % 12 ? 1.0f : 0.8f);
    }
}

// The harmonic series of f0 up to topHz; `odd` takes the even harmonics away (at 1 only the odd remain).
inline void harmonicTones(double f0, double odd, double topHz, Tones& out) noexcept HBA_NONBLOCKING {
    out.count = 0;
    if (!(f0 > 1.0))
        return;
    const float even = static_cast<float>(1.0 - std::clamp(odd, 0.0, 1.0));
    for (int n = 1; n < 4096; ++n) {
        const double hz = f0 * static_cast<double>(n);
        if (hz > topHz)
            break;
        if (hz >= kLowestToneHz)
            out.add(static_cast<float>(hz), (n % 2 == 1) ? 1.0f : even);
    }
}

// The notes MIDI holds when they set the target (MIDI Notes on and a chord held or latched): their pitch classes and
// the lowest. Empty (lowest -1) when the parameters set it.
struct Held {
    std::uint16_t classes = 0;
    int lowest = -1;
};

// A Notes target's pitch classes and the class of its root.
inline std::uint16_t targetClasses(const Params& p, Held held) noexcept HBA_NONBLOCKING {
    return held.lowest >= 0 ? held.classes : rotateClasses(notesSet(p), p.choice(ParamId::root));
}
inline int targetRootClass(const Params& p, Held held) noexcept HBA_NONBLOCKING {
    return held.lowest >= 0 ? held.lowest % 12 : p.choice(ParamId::root);
}
// A Harmonics target's fundamental: the lowest held note, or Root in Octave.
inline double harmonicsHz(const Params& p, Held held) noexcept HBA_NONBLOCKING {
    return held.lowest >= 0 ? hba::dsp::midiToHz(static_cast<double>(held.lowest))
                            : harmonicsRootHz(p.choice(ParamId::root), p.choice(ParamId::octave));
}
// Where Stretch spreads pitches from: a Harmonics target's fundamental, else its root in the octave below middle C.
inline double pivotHz(const Params& p, Held held) noexcept HBA_NONBLOCKING {
    if (static_cast<Target>(p.choice(ParamId::target)) == Target::harmonics)
        return harmonicsHz(p, held);
    return hba::dsp::midiToHz(48.0 + targetRootClass(p, held));
}
// The tones of a Notes or Harmonics target up to topHz, moved by `bendSt`. A Sidechain target's tones are what it
// hears (none here).
inline void targetTones(const Params& p, Held held, double bendSt, double topHz, Tones& out) noexcept HBA_NONBLOCKING {
    switch (static_cast<Target>(p.choice(ParamId::target))) {
    case Target::harmonics:
        harmonicTones(harmonicsHz(p, held) * std::exp2(bendSt / 12.0), static_cast<double>(p[ParamId::odd]), topHz,
                      out);
        return;
    case Target::notes:
        noteTones(targetClasses(p, held), targetRootClass(p, held), topHz, bendSt, out);
        return;
    default:
        out.count = 0;
        return;
    }
}

// How strongly a tone `semitones` away draws a partial, for a Reach of `reach` semitones.
inline double kernel(double semitones, double reach) noexcept HBA_NONBLOCKING {
    const double r = std::max(reach, 0.05);
    const double x = semitones / r;
    return x * x > 60.0 ? 0.0 : std::exp(-0.5 * x * x);
}
// Tones further than this many Reaches away draw nothing worth counting.
inline constexpr double kReachSpan = 3.5;
// A partial's pull toward staying where it is, against the tones' weights: with no tone within reach it stays.
inline constexpr double kStay = 0.05;

inline double semitonesBetween(double fromHz, double toHz) noexcept HBA_NONBLOCKING {
    return 12.0 * std::log2(std::max(toHz, 1.0e-3) / std::max(fromHz, 1.0e-3));
}

// The pitch a partial plays, as a ratio to its own: `toward` (semitones to its target) times Morph, then Shift,
// then Stretch, which spreads every pitch away from (or toward) `pivotHz` in proportion to its distance.
inline double playedRatio(double hz, double toward, double morph, double shiftSt, double stretch,
                          double pivotHz) noexcept HBA_NONBLOCKING {
    const double st = std::clamp(morph, 0.0, 1.0) * toward + shiftSt;
    const double moved = hz * std::exp2(st / 12.0);
    const double s = std::clamp(stretch, -1.0, 1.0) * 0.5;
    const double stretched = s == 0.0 ? moved : pivotHz * std::pow(std::max(moved, 1.0e-3) / pivotHz, 1.0 + s);
    return stretched / std::max(hz, 1.0e-3);
}

// Where one partial alone goes: the targets with the share of its amplitude each takes. For a lone partial the
// optimal transport is exactly this share-out (there is nothing else for it to be ordered against). Past kMaxShares
// the smallest go to the others: what they carry is too little to draw.
inline constexpr int kMaxShares = 16;
struct Share {
    float hz = 0.0f;     // the target it heads for (its own pitch for the share that stays)
    float share = 0.0f;  // the fraction of its amplitude the transport gives it
    float energy = 0.0f; // the fraction of its energy heard there (energyShares)
};
struct Shares {
    std::array<Share, kMaxShares> share{};
    int count = 0;
};

// How much of a partial's energy one share of it is heard with. Each copy plays at its share's amplitude and the
// partial keeps its energy (the engine's mover, place()), so a share's part of the energy is share^2 over the sum of
// the shares' squares: a split leans toward its larger share, which keeps a moved chord clean rather than smeared.
inline double energyShare(double share, double sumOfSquares) noexcept HBA_NONBLOCKING {
    return sumOfSquares > 0.0 ? share * share / sumOfSquares : 0.0;
}

// How much of a partial at `hz` the target pulls away from where it is, 0..1: everything but its share that stays
// (kStay against the tones' weights within reach, as sharesOf and the engine's transport weigh them). The Field
// draws it as the glow around each tone.
inline double pullOf(double hz, const Tones& tones, double reach) noexcept HBA_NONBLOCKING {
    double total = kStay;
    for (int i = 0; i < tones.count; ++i) {
        const auto& t = tones.tone[static_cast<std::size_t>(i)];
        const double d = semitonesBetween(hz, static_cast<double>(t.hz));
        if (std::abs(d) <= kReachSpan * reach)
            total += static_cast<double>(t.weight) * kernel(d, reach);
    }
    return 1.0 - kStay / total;
}

// Stack: every partial also sung at the target's tones nearest the voicing's intervals from where it lands.
inline constexpr int kMaxVoices = 3;
struct Voicing {
    std::array<double, kMaxVoices> semitones{};
    int count = 0;
};
// In choices::voicing's order. A third is asked for at 3.5 semitones, so a chord's own third (major or minor) is
// the nearest.
inline constexpr std::array<Voicing, 6> kVoicings{{
    {{3.5, 7.0, 0.0}, 2},
    {{7.0, 12.0, 0.0}, 2},
    {{3.5, 7.0, 10.5}, 3},
    {{-12.0, 12.0, 0.0}, 2},
    {{5.0, 7.0, 0.0}, 2},
    {{-12.0, 7.0, 15.5}, 3},
}};
// A voice is sung only where the target has a tone this close to its interval, and never on the partial's own.
inline constexpr double kVoiceSnap = 1.5;
inline constexpr double kVoiceApart = 0.5;
// Each voice fades in over this long from when Strum lets it in.
inline constexpr double kStrumFadeSec = 0.04;

// The tone a voice `want` semitones from `baseHz` is sung at: the target's nearest within kVoiceSnap (the heavier,
// then the lower, where two are as near), or 0 where none is, or where `want` asks for the partial's own pitch (an
// octave voicing moved an octave by Register). Tones are ascending, so only those within the snap are looked at.
inline double voiceHz(double baseHz, double want, const Tones& tones) noexcept HBA_NONBLOCKING {
    if (std::abs(want) < kVoiceApart || !(baseHz > 0.0))
        return 0.0;
    const double lowest = baseHz * std::exp2((want - kVoiceSnap - 1.0e-6) / 12.0);
    const double highest = baseHz * std::exp2((want + kVoiceSnap + 1.0e-6) / 12.0);
    int i = 0;
    for (int hi = tones.count; i < hi;) {
        const int mid = (i + hi) / 2;
        if (static_cast<double>(tones.tone[static_cast<std::size_t>(mid)].hz) < lowest)
            i = mid + 1;
        else
            hi = mid;
    }
    double best = 0.0, bestMiss = kVoiceSnap, bestWeight = 0.0;
    for (; i < tones.count; ++i) {
        const auto& t = tones.tone[static_cast<std::size_t>(i)];
        if (static_cast<double>(t.hz) > highest)
            break;
        const double d = semitonesBetween(baseHz, static_cast<double>(t.hz));
        if (std::abs(d) < kVoiceApart)
            continue;
        const double miss = std::abs(d - want);
        const auto w = static_cast<double>(t.weight);
        if (miss < bestMiss - 1.0e-9 || (std::abs(miss - bestMiss) <= 1.0e-9 && w > bestWeight)) {
            best = static_cast<double>(t.hz);
            bestMiss = miss;
            bestWeight = w;
        }
    }
    return best;
}

// Stack's balance: what the partial and each voice keep of their share (the partial's energy is kept either way).
inline double stackPartialWeight(double stack) noexcept HBA_NONBLOCKING {
    return std::clamp(2.0 * (1.0 - stack), 0.0, 1.0);
}
inline double stackVoiceWeight(double stack) noexcept HBA_NONBLOCKING { return std::clamp(2.0 * stack, 0.0, 1.0); }

// Where Spread puts voice `voice` (1-based), -1 left to +1 right, and the constant-power gains it plays at.
inline double voicePan(int voice, double spread) noexcept HBA_NONBLOCKING {
    constexpr std::array<double, kMaxVoices> side{-1.0, 1.0, 0.0};
    return voice >= 1 && voice <= kMaxVoices ? std::clamp(spread, 0.0, 1.0) * side[static_cast<std::size_t>(voice - 1)]
                                             : 0.0;
}
inline std::pair<double, double> panGains(double pan) noexcept HBA_NONBLOCKING {
    const double a = (std::clamp(pan, -1.0, 1.0) + 1.0) * 0.25 * 3.14159265358979323846;
    return {std::sqrt(2.0) * std::cos(a), std::sqrt(2.0) * std::sin(a)};
}

// How far (0..1) a voice has risen from its partial toward its tone `seconds` after it came in, with Bloom's time
// constant; the engine glides once a hop, which this samples exactly at every hop.
inline double bloomRisen(double seconds, double bloomSec) noexcept HBA_NONBLOCKING {
    if (seconds <= 0.0)
        return 0.0;
    return bloomSec > 1.0e-4 ? 1.0 - std::exp(-seconds / bloomSec) : 1.0;
}
// When voice `voice` (1-based) comes in after its partial starts.
inline double strumAt(int voice, double strumSec) noexcept HBA_NONBLOCKING {
    return static_cast<double>(std::max(voice - 1, 0)) * std::max(strumSec, 0.0);
}

// Drift: each voice wanders around its tone, each side at its own rate and phase, by up to `cents`.
inline double driftCents(int voice, int side, double seconds, double cents) noexcept HBA_NONBLOCKING {
    constexpr std::array<double, kMaxVoices> rate{0.21, 0.29, 0.37};
    constexpr std::array<double, kMaxVoices> phase{0.0, 2.1, 4.2};
    if (voice < 1 || voice > kMaxVoices || cents <= 0.0)
        return 0.0;
    const auto v = static_cast<std::size_t>(voice - 1);
    return cents * std::sin(2.0 * 3.14159265358979323846 * rate[v] * seconds + phase[v] + 1.3 * side);
}

// Shade: a voice's gain for sitting `semitones` above its partial.
inline double shadeGain(double semitones, double shadeDbPerOctave) noexcept HBA_NONBLOCKING {
    return std::pow(10.0, shadeDbPerOctave * semitones / 12.0 / 20.0);
}

// Shares smaller than this are not heard apart: they go to the others.
inline constexpr double kMinShare = 0.02;

inline Shares sharesOf(double hz, const Tones& tones, double reach) noexcept HBA_NONBLOCKING {
    // Every tone within reach takes its weight, as the engine's transport gives it (mover.h, transport()), and the
    // shares too small to hear go to the others; when all are, the largest takes the whole.
    std::array<Share, kMaxTones + 1> all{};
    int count = 0;
    double total = kStay;
    for (int i = 0; i < tones.count; ++i) {
        const auto& t = tones.tone[static_cast<std::size_t>(i)];
        const double d = semitonesBetween(hz, static_cast<double>(t.hz));
        if (std::abs(d) <= kReachSpan * reach)
            total += static_cast<double>(t.weight) * kernel(d, reach);
    }
    all[static_cast<std::size_t>(count++)] = {static_cast<float>(hz), static_cast<float>(kStay / total)};
    for (int i = 0; i < tones.count; ++i) {
        const auto& t = tones.tone[static_cast<std::size_t>(i)];
        const double d = semitonesBetween(hz, static_cast<double>(t.hz));
        if (std::abs(d) > kReachSpan * reach)
            continue;
        const double w = static_cast<double>(t.weight) * kernel(d, reach);
        if (w > 0.0)
            all[static_cast<std::size_t>(count++)] = {t.hz, static_cast<float>(w / total)};
    }
    int best = 0;
    int heard = 0;
    for (int i = 0; i < count; ++i) {
        const auto& sh = all[static_cast<std::size_t>(i)];
        best = sh.share > all[static_cast<std::size_t>(best)].share ? i : best;
        if (static_cast<double>(sh.share) >= kMinShare)
            all[static_cast<std::size_t>(heard++)] = sh;
    }
    Shares out;
    if (heard == 0) {
        out.share[0] = {all[static_cast<std::size_t>(best)].hz, 1.0f, 1.0f};
        out.count = 1;
        return out;
    }
    while (heard > kMaxShares) {
        int smallest = 0;
        for (int i = 1; i < heard; ++i)
            if (all[static_cast<std::size_t>(i)].share < all[static_cast<std::size_t>(smallest)].share)
                smallest = i;
        std::copy(all.begin() + smallest + 1, all.begin() + heard, all.begin() + smallest);
        --heard;
    }
    double kept = 0.0;
    for (int i = 0; i < heard; ++i) {
        out.share[static_cast<std::size_t>(out.count++)] = all[static_cast<std::size_t>(i)];
        kept += static_cast<double>(all[static_cast<std::size_t>(i)].share);
    }
    double squares = 0.0;
    for (int i = 0; i < out.count; ++i) {
        auto& sh = out.share[static_cast<std::size_t>(i)];
        sh.share = static_cast<float>(sh.share / kept);
        squares += static_cast<double>(sh.share) * sh.share;
    }
    for (int i = 0; i < out.count; ++i) {
        auto& sh = out.share[static_cast<std::size_t>(i)];
        sh.energy = static_cast<float>(energyShare(sh.share, squares));
    }
    return out;
}

// Echo: the note value of one repeat at the tempo.
inline double echoSeconds(int timeChoice, double bpm) noexcept HBA_NONBLOCKING {
    const double q = choices::echoQuarters[static_cast<std::size_t>(
        std::clamp(timeChoice, 0, static_cast<int>(choices::echoQuarters.size()) - 1))];
    return q * 60.0 / std::clamp(bpm, 20.0, 999.0);
}

// The longest repeat the loop holds.
inline constexpr double kMaxEchoSeconds = 4.0;

// The time of one repeat as it plays: the note value, held between one analysis window and a sample (the echo's own
// STFT sits in the loop) and kMaxEchoSeconds.
inline double playedEchoSeconds(int timeChoice, double bpm, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
    return std::clamp(echoSeconds(timeChoice, bpm), static_cast<double>(fftSizeFor(sr) + 1) / sr, kMaxEchoSeconds);
}

// What one pass round the echo does to a frequency, in dB: Echo Tilt spread evenly over log frequency from 100 Hz to
// 10 kHz, the louder end at 0 dB so that no pass gains.
inline double echoTiltDb(double hz, double tiltDb) noexcept HBA_NONBLOCKING {
    const double x = std::clamp(std::log2(std::max(hz, 1.0) / 100.0) / std::log2(100.0), 0.0, 1.0);
    return tiltDb * x - std::max(0.0, tiltDb);
}

// The low guard's split: kept below 0.45 of the sample rate.
inline double clampGuardHz(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    return std::clamp(hz, 40.0, std::min(300.0, 0.45 * std::max(sampleRate, 8000.0)));
}

// The guard splits at a bin of the analysis: the first bin at or above Guard Below. A steady partial moves when its
// peak bin (its frequency, rounded to a bin) is at or past the split; below it nothing moves.
inline int guardSplitBin(double guardHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double binHz = sampleRate / fftSizeFor(sampleRate);
    return static_cast<int>(std::ceil(clampGuardHz(guardHz, sampleRate) / binHz));
}
inline bool aboveGuard(double hz, double guardHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double binHz = sampleRate / fftSizeFor(sampleRate);
    return std::lround(hz / binHz) >= guardSplitBin(guardHz, sampleRate);
}
// Where the split falls: the guard moves whole bins, so a partial moves from half a bin under the first one above.
inline double guardSplitHz(double guardHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double binHz = sampleRate / fftSizeFor(sampleRate);
    return (guardSplitBin(guardHz, sampleRate) - 0.5) * binHz;
}

// How much of a partial at `hz` is heard at `playedHz` with the guard on. The engine moves its lobe (the peak's bin
// and kGuardLobe either side, a Hann window's) whole bins at a time, from the split up: what lands under the split
// is dropped, and the lobe's bins under it are never taken, so they stay where they are, heard with the partial only
// when it does not move.
inline constexpr int kGuardLobe = 2;
inline double hannLobe(double offsetBins) noexcept HBA_NONBLOCKING {
    const double d = std::abs(offsetBins);
    if (d < 1.0e-9)
        return 1.0;
    if (std::abs(d - 1.0) < 1.0e-9)
        return 0.5;
    const double x = 3.14159265358979323846 * d;
    return std::abs(std::sin(x) / x / (1.0 - d * d));
}
inline double guardKeeps(double hz, double playedHz, double guardHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double binHz = sampleRate / fftSizeFor(sampleRate);
    const double at = hz / binHz;
    const auto peak = static_cast<int>(std::lround(at));
    const auto shift = static_cast<int>(std::lround((playedHz - hz) / binHz));
    const int split = guardSplitBin(guardHz, sampleRate);
    double all = 0.0, kept = 0.0;
    for (int k = std::max(1, peak - kGuardLobe); k <= peak + kGuardLobe; ++k) {
        const double w = hannLobe(k - at);
        all += w * w;
        if (k < split ? shift == 0 : k + shift >= split)
            kept += w * w;
    }
    return all > 0.0 ? kept / all : 0.0;
}

// Nothing is moved into the guard either: with it on, the target keeps only the tones above the split (the engine's
// main and echo paths and the Glide page's map all read this).
inline void keepAboveGuard(Tones& tones, double guardHz, double sampleRate) noexcept HBA_NONBLOCKING {
    int kept = 0;
    for (int i = 0; i < tones.count; ++i)
        if (aboveGuard(static_cast<double>(tones.tone[static_cast<std::size_t>(i)].hz), guardHz, sampleRate))
            tones.tone[static_cast<std::size_t>(kept++)] = tones.tone[static_cast<std::size_t>(i)];
    tones.count = kept;
}

} // namespace cn::law
