// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9 canonical parameter catalog, enums, scaling, and formatting.
#pragma once

#include <hba/core/automation.h>

#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace vl {

enum class ParamKind : std::uint8_t { continuous, choice, toggle };

enum class OscMode : std::uint8_t {
    hyperSaw = 0,
    classicVa = 1,
    wavetable = 2,
    wavePwm = 3,
    formant = 4,
    hyperPulse = 5,
    grainComplex = 6,
    tzfm = 7,
};

enum class SubShape : std::uint8_t {
    sine = 0,
    triangle = 1,
    square = 2,
    directSine = 3,
    directTri = 4,
    directPunch = 5,
};

enum class Filt1Type : std::uint8_t {
    lp24 = 0,
    lp12 = 1,
    ladder24 = 2,
    ladder18 = 3,
    ladder12 = 4,
    ladder6 = 5,
    hp12 = 6,
    bp12 = 7,
    notch = 8,
    vowel = 9,
    combPos = 10,
    combNeg = 11,
    stagger5 = 12,
    freqShift = 13,
    variSlope = 14,
};

enum class Filt2Type : std::uint8_t {
    lp12 = 0,
    lp24 = 1,
    hp12 = 2,
    bp12 = 3,
    notch = 4,
    ladder24 = 5,
    vowel = 6,
    combPos = 7,
    combNeg = 8,
    bypass = 9,
    stagger5 = 10,
    freqShift = 11,
    variSlope = 12,
};

enum class FilterRouting : std::uint8_t {
    serial4 = 0,
    serial6 = 1,
    parallel = 2,
    split = 3,
};

// Filter Balance mixes the two filters' outputs: -1 is Filter 1's alone, +1 Filter 2's alone, Centre half
// of each (a linear crossfade). In Serial 4 the two outputs are taps of one chain (after Filter 1, after
// Filter 2, which filters Filter 1's output); in Parallel and Split they are two filters side by side.
// Serial 6 always runs Filter 2 after its six-pole stage, so Balance does nothing there.
constexpr bool filterBalanceApplies(FilterRouting routing) noexcept { return routing != FilterRouting::serial6; }

// Filter 2's share of the output (0..1) at a balance of -1..1; Filter 1 has the rest.
constexpr double filterBalanceShare(double balance) noexcept {
    const double share = 0.5 * (balance + 1.0);
    return share < 0.0 ? 0.0 : (share > 1.0 ? 1.0 : share);
}

enum class SatType : std::uint8_t {
    off = 0,
    lightAsym = 1,
    softAsym = 2,
    tubeAsym = 3,
    hardAsym = 4,
    parabolicC1 = 5,
    sineFold = 6,
    digitalWrap = 7,
    bitRate = 8,
    rectifier = 9,
    softBounce = 10,
    rateFollow = 11,
    mintDrive = 12,
    curryDrive = 13,
    saffronFuzz = 14,
    onionBite = 15,
    chiliMetal = 16,
};

enum class CharacterMode : std::uint8_t {
    clean = 0,
    vintageAir = 1,
    analogBoost = 2,
    disperser = 3,
    fixedPoint24 = 4,
    bassEnhancer = 5,
    stereoWidener = 6,
    speakerCab = 7,
};

// The two LFOs play the studio's shared lane shapes, modes and musical time (hba/dsp/lane_math.h), the same
// ones Tract Form's modulators play: a Shape or Mode choice's index is the LaneWaveform or LaneMode it names.
using LfoShape = hba::dsp::LaneWaveform;
using LfoMode = hba::dsp::LaneMode;

inline constexpr int kLfoLaneCount = 2;
using LfoCurves = std::array<hba::dsp::Curve, kLfoLaneCount>;

LfoCurves defaultLfoCurves() noexcept;

enum class Lfo1Dest : std::uint8_t {
    cutoff1 = 0,
    cutoffBoth = 1,
    wtMorph = 2,
    pitch = 3,
    hyperDetune = 4,
    shapePw = 5,
    filterBalance = 6,
    drive = 7,
    filterFm = 8,
    envMorph = 9,
    envDrive = 10,
};

enum class Lfo2Dest : std::uint8_t {
    wtMorph = 0,
    cutoff2 = 1,
    osc2Pitch = 2,
    shapePw = 3,
    phaserFreq = 4,
    fmAmount = 5,
    res1 = 6,
    pan = 7,
    filterFm = 8,
    envFm = 9,
    envSync = 10,
    envPitch = 11,
};

enum class PlayMode : std::uint8_t {
    poly16 = 0,
    mono = 1,
    legato = 2,
    monoPunch = 3,
    unison2 = 4,
    unison4 = 5,
    unison4Spread = 6,
};

// 32-slot modulation matrix, persisted in state and presets rather than as host parameters.
// Saved matrices with fewer slots load with the rest off.
inline constexpr int kModSlotCount = 32;

enum class ModSource : std::uint8_t {
    off = 0,
    velocity = 1,
    modWheel = 2,
    aftertouch = 3,
    timbre = 4,
    keyTrack = 5,
    envAmp = 6,
    envFilt = 7,
    lfo1 = 8,
    lfo2 = 9,
    // The eight macros: featured controls whose only job is to move whatever they are routed to.
    macro1 = 10,
    macro2 = 11,
    macro3 = 12,
    macro4 = 13,
    macro5 = 14,
    macro6 = 15,
    macro7 = 16,
    macro8 = 17,
    // Added later, so saved matrices keep their meaning. The pitch wheel a voice follows, -1..1 of its range: its own
    // channel's on top of the channel-wide one for a note on an MPE member channel, the channel-wide one otherwise.
    bend = 18,
    count = 19,
};

inline constexpr int kMacroCount = 8;

// Whether a source swings both ways (-1..1: the LFOs, the timbre slide about its centre, the key about
// middle C, the bend) or rises from rest (0..1: velocity, the wheel, aftertouch, the envelopes, the macros). The
// engine produces each source in that range, a route's response map spreads it across its width, and
// the editor draws it so.
constexpr bool modSourceBipolar(ModSource s) noexcept {
    return s == ModSource::lfo1 || s == ModSource::lfo2 || s == ModSource::timbre || s == ModSource::keyTrack ||
           s == ModSource::bend;
}

enum class ModDest : std::uint8_t {
    cutoff1 = 0,
    cutoff2 = 1,
    res1 = 2,
    res2 = 3,
    drive = 4,
    wtMorph = 5,
    osc1Shape = 6,
    osc2Pitch = 7,
    fmAmount = 8,
    syncAmount = 9,
    ringMod = 10,
    filterBalance = 11,
    phaserFreq = 12,
    pan = 13,
    // Added later, so saved matrices keep their meaning: every other continuous control.
    hyperDetune = 14,
    hyperDensity = 15,
    hyperSpread = 16,
    oscBalance = 17,
    subLevel = 18,
    noiseLevel = 19,
    osc2Fine = 20,
    keyTrack = 21,
    filtEnvAmt = 22,
    ampAttack = 23,
    ampDecay = 24,
    ampSustain = 25,
    ampRelease = 26,
    filtAttack = 27,
    filtDecay = 28,
    filtSustain = 29,
    filtRelease = 30,
    lfo1Rate = 31,
    lfo1Amt = 32,
    lfo2Rate = 33,
    lfo2Amt = 34,
    phaserMix = 35,
    phaserRate = 36,
    chorusMix = 37,
    delayMix = 38,
    delayTime = 39,
    reverbMix = 40,
    reverbDecay = 41,
    glide = 42,
    level = 43,
    monoSubHz = 44,
    // The LFOs' musical time (after the rest, so saved matrices keep their meaning).
    lfo1Speed = 45,
    lfo1Phase = 46,
    lfo1Swing = 47,
    lfo2Speed = 48,
    lfo2Phase = 49,
    lfo2Swing = 50,
    count = 51,
};

// A route: its source, bent by its response map, times its amount, times the destination's reach. The map
// reads the source across its range (modSourceBipolar) and sends -1..1; an empty map passes the source
// through unchanged, as every route did before maps.
struct ModSlot {
    ModSource source = ModSource::off;
    ModDest dest = ModDest::cutoff1;
    float amount = 0.0f; // [-1.0, +1.0]
    hba::dsp::MapCurve map{};

    bool operator==(const ModSlot&) const = default;
};

using ModMatrix = std::array<ModSlot, kModSlotCount>;

std::string_view modSourceName(ModSource s) noexcept;
std::string_view modDestName(ModDest d) noexcept;
std::optional<ModSource> findModSource(std::string_view name) noexcept;
std::optional<ModDest> findModDest(std::string_view name) noexcept;
ModMatrix defaultModMatrix() noexcept;

inline constexpr std::array<int, 3> kQualityFactors{1, 2, 4};
inline constexpr std::array<int, 5> kBendSemitones{2, 5, 7, 12, 24};
inline constexpr std::array<int, 5> kOctaveOffsets{-24, -12, 0, 12, 24};
// The tempos a host's transport can reach the engine with, which the LFOs follow.
inline constexpr double kMinBpm = 20.0;
inline constexpr double kMaxBpm = 400.0;

enum class ParamId : std::size_t {
    // The assignable macros come first so Live's device panel and Push show them first
    macro1 = 0,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // The eight a controller reaches for next
    cutoff1,
    res1,
    drive,
    filterBalance,
    cutoff2,
    hyperDetune,
    hyperDensity,
    wtMorph,

    osc1Mode,
    osc1Wave,
    hyperSpread,
    osc1Shape,
    subLevel,
    subShape,
    noiseLevel,

    osc2Mode,
    osc2Wave,
    osc2Semi,
    osc2Fine,
    oscBalance,
    syncAmount,
    fmAmount,
    ringMod,

    filt1Type,
    filt2Type,
    res2,
    filterRouting,
    cutoffLink,
    keyTrack,
    satType,
    satPost,
    ladderPreSat,
    vintageAir,
    filtEnvAmt,

    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    filtAttack,
    filtDecay,
    filtSustain,
    filtRelease,

    // The two LFOs: twelve controls each, in LfoField's order
    lfo1Shape,
    lfo1Mode,
    lfo1Length,
    lfo1Feel,
    lfo1Rate,
    lfo1Speed,
    lfo1Phase,
    lfo1Swing,
    lfo1Sustain,
    lfo1Loop,
    lfo1Dest,
    lfo1Amt,
    lfo2Shape,
    lfo2Mode,
    lfo2Length,
    lfo2Feel,
    lfo2Rate,
    lfo2Speed,
    lfo2Phase,
    lfo2Swing,
    lfo2Sustain,
    lfo2Loop,
    lfo2Dest,
    lfo2Amt,

    phaserMix,
    phaserRate,
    chorusMix,
    delayMix,
    delayTime,
    reverbMix,
    reverbDecay,

    playMode,
    glide,
    bendRange,
    octave,
    quality,
    outputGain,
    monoSubHz,
    touchPlay,
    refPitch,

    count
};

// Whether an oscillator in `mode` reads a control the two oscillators share, or its own table (osc1Wave, osc2Wave).
// The editor dims a control neither oscillator reads; the engine test "A dimmed oscillator control changes nothing"
// holds each answer to the sound.
constexpr bool oscModeReads(OscMode mode, ParamId id) noexcept {
    const bool swarm = mode == OscMode::hyperSaw || mode == OscMode::hyperPulse;
    switch (id) {
    case ParamId::hyperDensity:
        return swarm;
    case ParamId::hyperDetune:
        return swarm || mode == OscMode::grainComplex || mode == OscMode::tzfm;
    case ParamId::hyperSpread:
        return swarm || mode == OscMode::formant || mode == OscMode::grainComplex || mode == OscMode::tzfm;
    case ParamId::wtMorph:
        return mode != OscMode::hyperSaw;
    case ParamId::osc1Shape:
        return mode != OscMode::wavetable;
    case ParamId::osc1Wave:
    case ParamId::osc2Wave:
        return !swarm;
    default:
        return true;
    }
}

// The Unison play modes detune their stacked voices apart by Detune, whatever the oscillators' modes.
constexpr bool unisonDetunes(PlayMode mode) noexcept {
    return mode == PlayMode::unison2 || mode == PlayMode::unison4 || mode == PlayMode::unison4Spread;
}

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);

// An LFO's controls, in the order each LFO lists them.
enum class LfoField : std::uint8_t {
    shape,   // LfoShape
    mode,    // LfoMode: Sync, Retrig, Envelope, Free, Free R
    length,  // a straight note value, hba::dsp::kLaneLengthLabels
    feel,    // Straight, Dotted, Triplet
    rate,    // Hz, for Free and Free R
    speed,   // reads the cycle faster or slower in hba::dsp::kLaneSpeeds' steps
    phase,   // degrees
    swing,   // 0.5 (straight) .. 0.75
    sustain, // Envelope: where the cycle holds while the note is held
    loop,    // Envelope: run from the start to the sustain and round again while held
    dest,
    depth,
    count
};
inline constexpr int kLfoFieldCount = static_cast<int>(LfoField::count);

constexpr ParamId lfoParam(int lane, LfoField field) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::lfo1Shape) + (lane > 0 ? kLfoFieldCount : 0) +
                                static_cast<int>(field));
}
static_assert(lfoParam(0, LfoField::depth) == ParamId::lfo1Amt && lfoParam(1, LfoField::shape) == ParamId::lfo2Shape &&
                  lfoParam(1, LfoField::depth) == ParamId::lfo2Amt,
              "each LFO lists its controls in LfoField's order");

// What a matrix destination moves and how far. `reach` is the swing of a route at full depth: in
// octaves for a parameter on a logarithmic scale (cutoffs, times, rates), otherwise in the
// parameter's own units (semitones, cents, dB, 0..1). Per-voice destinations follow each voice's
// own sources; the rest (the LFOs, the effects, the mono crossover) are shared by every voice and
// follow the newest one. The engine applies these numbers and the editor draws them.
struct ModDestInfo {
    ParamId param = ParamId::count; // the control it moves; ParamId::count for none
    double reach = 1.0;
    bool perVoice = true;
};

constexpr ModDestInfo modDestInfo(ModDest d) noexcept {
    switch (d) {
    case ModDest::cutoff1:
        return {ParamId::cutoff1, 4.0};
    case ModDest::cutoff2:
        return {ParamId::cutoff2, 4.0};
    case ModDest::res1:
        return {ParamId::res1, 0.65};
    case ModDest::res2:
        return {ParamId::res2, 0.65};
    case ModDest::drive:
        return {ParamId::drive, 0.75};
    case ModDest::wtMorph:
        return {ParamId::wtMorph, 0.75};
    case ModDest::osc1Shape:
        return {ParamId::osc1Shape, 0.65};
    case ModDest::osc2Pitch:
        return {ParamId::osc2Semi, 12.0};
    case ModDest::fmAmount:
        return {ParamId::fmAmount, 0.75};
    case ModDest::syncAmount:
        return {ParamId::syncAmount, 0.75};
    case ModDest::ringMod:
        return {ParamId::ringMod, 0.75};
    case ModDest::filterBalance:
        return {ParamId::filterBalance, 1.0};
    case ModDest::phaserFreq:
        return {ParamId::count, 1.0, false};
    case ModDest::pan:
        return {ParamId::count, 1.0};
    case ModDest::hyperDetune:
        return {ParamId::hyperDetune, 0.6};
    case ModDest::hyperDensity:
        return {ParamId::hyperDensity, 4.0};
    case ModDest::hyperSpread:
        return {ParamId::hyperSpread, 0.75};
    case ModDest::oscBalance:
        return {ParamId::oscBalance, 1.0};
    case ModDest::subLevel:
        return {ParamId::subLevel, 0.75};
    case ModDest::noiseLevel:
        return {ParamId::noiseLevel, 0.5};
    case ModDest::osc2Fine:
        return {ParamId::osc2Fine, 50.0};
    case ModDest::keyTrack:
        return {ParamId::keyTrack, 0.75};
    case ModDest::filtEnvAmt:
        return {ParamId::filtEnvAmt, 1.0};
    case ModDest::ampAttack:
        return {ParamId::ampAttack, 4.0};
    case ModDest::ampDecay:
        return {ParamId::ampDecay, 4.0};
    case ModDest::ampSustain:
        return {ParamId::ampSustain, 0.75};
    case ModDest::ampRelease:
        return {ParamId::ampRelease, 4.0};
    case ModDest::filtAttack:
        return {ParamId::filtAttack, 4.0};
    case ModDest::filtDecay:
        return {ParamId::filtDecay, 4.0};
    case ModDest::filtSustain:
        return {ParamId::filtSustain, 0.75};
    case ModDest::filtRelease:
        return {ParamId::filtRelease, 4.0};
    case ModDest::lfo1Rate:
        return {ParamId::lfo1Rate, 3.0, false};
    case ModDest::lfo1Amt:
        return {ParamId::lfo1Amt, 1.0, false};
    case ModDest::lfo2Rate:
        return {ParamId::lfo2Rate, 3.0, false};
    case ModDest::lfo2Amt:
        return {ParamId::lfo2Amt, 1.0, false};
    case ModDest::phaserMix:
        return {ParamId::phaserMix, 0.75, false};
    case ModDest::phaserRate:
        return {ParamId::phaserRate, 3.0, false};
    case ModDest::chorusMix:
        return {ParamId::chorusMix, 0.75, false};
    case ModDest::delayMix:
        return {ParamId::delayMix, 0.75, false};
    case ModDest::delayTime:
        return {ParamId::delayTime, 2.0, false};
    case ModDest::reverbMix:
        return {ParamId::reverbMix, 0.75, false};
    case ModDest::reverbDecay:
        return {ParamId::reverbDecay, 2.0, false};
    case ModDest::glide:
        return {ParamId::glide, 1.0};
    case ModDest::level: // each voice's level, in dB; drawn on the Output control
        return {ParamId::outputGain, 24.0};
    case ModDest::monoSubHz:
        return {ParamId::monoSubHz, 1.5, false};
    // Speed moves in octaves and plays the step it lands nearest; phase in degrees; swing in its own units.
    case ModDest::lfo1Speed:
        return {ParamId::lfo1Speed, 2.0, false};
    case ModDest::lfo1Phase:
        return {ParamId::lfo1Phase, 180.0, false};
    case ModDest::lfo1Swing:
        return {ParamId::lfo1Swing, 0.125, false};
    case ModDest::lfo2Speed:
        return {ParamId::lfo2Speed, 2.0, false};
    case ModDest::lfo2Phase:
        return {ParamId::lfo2Phase, 180.0, false};
    case ModDest::lfo2Swing:
        return {ParamId::lfo2Swing, 0.125, false};
    case ModDest::count:
        break;
    }
    return {};
}

// The destination that moves a control, if any.
constexpr std::optional<ModDest> modDestFor(ParamId id) noexcept {
    for (int i = 0; i < static_cast<int>(ModDest::count); ++i) {
        if (modDestInfo(static_cast<ModDest>(i)).param == id)
            return static_cast<ModDest>(i);
    }
    return std::nullopt;
}

struct ParamSpec {
    ParamId id;
    std::string_view key;
    std::string_view name;
    std::string_view unit;
    ParamKind kind;
    float min;
    float max;
    float def;
    float skew; // 0.0f = logarithmic (min > 0), 1.0f = linear, > 0 = power curve norm^skew
    std::span<const std::string_view> choices{};
    // A featured control is a candidate for a controller bank.
    bool featured = true;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
    bool automatable = true;
};

extern const std::array<ParamSpec, kParamCount> kParams;
struct Params;
inline constexpr std::size_t kMaxFeatured = 64;

inline const ParamSpec& spec(ParamId id) noexcept HBA_NONBLOCKING { return kParams[static_cast<std::size_t>(id)]; }

std::optional<ParamId> findParam(std::string_view key) noexcept;

float clampValue(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING;
float toNormalised(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING;
float fromNormalised(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING;
std::string formatValue(const ParamSpec& s, float real);
// A typed value, read the way formatValue writes it ("2.4k", "350 ms", "-3 dB", "40%", "On", "90°", a
// choice's name; an LFO's speed as its step, "×2" or "÷1.5"). Clamped to the range; nothing if it cannot be
// read.
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

struct Params {
    std::array<float, kParamCount> values{};

    Params() noexcept { resetToDefaults(); }

    void resetToDefaults() noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < kParamCount; ++i)
            values[i] = kParams[i].def;
    }

    float& operator[](ParamId id) noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    float operator[](ParamId id) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }

    bool flag(ParamId id) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)] >= 0.5f; }
    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        const int n = static_cast<int>(s.choices.size());
        if (n <= 0)
            return 0;
        const int v = static_cast<int>(std::lround(values[static_cast<std::size_t>(id)]));
        return v < 0 ? 0 : (v >= n ? n - 1 : v);
    }
};

// What the matrix adds to an LFO's time, in each destination's own units: octaves of rate and of speed,
// degrees of phase, and swing.
struct LfoTimeMods {
    double rateOctaves = 0.0;
    double speedOctaves = 0.0;
    double phaseDeg = 0.0;
    double swing = 0.0;
};

// When LFO `lane` plays (hba::dsp::LaneTime): its mode; one cycle in quarter notes, the length stretched by
// the feel and read at the speed's step; the straight length the shape is drawn on; its free rate in Hz
// times the speed's step; the step, feel, swing and phase; and the Envelope mode's sustain and loop. The
// engine plays it and the editor draws it, so both read this one definition: as the controls set it, or with
// what the matrix adds (the engine's, every sample).
hba::dsp::LaneTime lfoTime(const Params& params, int lane) noexcept HBA_NONBLOCKING;
hba::dsp::LaneTime lfoTime(const Params& params, int lane, const LfoTimeMods& mods) noexcept HBA_NONBLOCKING;

// The fastest an LFO's free rate goes under its routes, before its speed.
inline constexpr double kLfoMaxModHz = 30.0;

} // namespace vl
