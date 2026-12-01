// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence canonical parameter catalog, enums, scaling, and formatting.
#pragma once

#include "vl/nonblocking.h"

#include <hba/dsp/curve.h>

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

enum class LfoShape : std::uint8_t {
    sine = 0,
    triangle = 1,
    saw = 2,
    square = 3,
    sampleHold = 4,
    syncSine = 5,
    syncTriangle = 6,
    syncSaw = 7,
    syncSquare = 8,
    syncSampleHold = 9,
    custom = 10,
    syncCustom = 11,
};

inline constexpr bool isLfoSynced(int shapeIdx) noexcept VL_NONBLOCKING {
    return (shapeIdx >= 5 && shapeIdx <= 9) || shapeIdx == 11;
}

inline constexpr bool isLfoCustom(int shapeIdx) noexcept VL_NONBLOCKING { return shapeIdx == 10 || shapeIdx == 11; }

inline constexpr int kLfoLaneCount = 2;
using LfoCurves = std::array<hba::dsp::Curve, kLfoLaneCount>;

LfoCurves defaultLfoCurves() noexcept;
double lfoRateToBeats(float rateHz) noexcept VL_NONBLOCKING;
std::string_view formatSyncDivision(float rateHz) noexcept;

// A synced LFO's rate control picks one of these note values; each has a rate value that selects it.
inline constexpr int kSyncDivisionCount = 14;
float syncDivisionRate(int index) noexcept;
std::string_view syncDivisionLabel(int index) noexcept;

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

// 16-slot modulation matrix, persisted in state and presets rather than as host parameters.
// Saved matrices with fewer slots load with the rest off.
inline constexpr int kModSlotCount = 16;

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
    // The eight macros: host-automatable controls whose only job is to move whatever they are routed to.
    macro1 = 10,
    macro2 = 11,
    macro3 = 12,
    macro4 = 13,
    macro5 = 14,
    macro6 = 15,
    macro7 = 16,
    macro8 = 17,
    count = 18,
};

inline constexpr int kMacroCount = 8;

// Whether a source swings both ways (-1..1: the LFOs, the timbre slide about its centre, the key about
// middle C) or rises from rest (0..1: velocity, the wheel, aftertouch, the envelopes, the macros). The
// engine produces each source in that range, a route's response map spreads it across its width, and
// the editor draws it so.
constexpr bool modSourceBipolar(ModSource s) noexcept {
    return s == ModSource::lfo1 || s == ModSource::lfo2 || s == ModSource::timbre || s == ModSource::keyTrack;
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
    count = 45,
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

enum class ParamId : std::size_t {
    // Bank 1 (0..7): the assignable macros, first so Live's device panel and Push show them first
    macro1 = 0,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 2 (8..15): the eight a controller reaches for next
    cutoff1,
    res1,
    drive,
    filterBalance,
    cutoff2,
    hyperDetune,
    hyperDensity,
    wtMorph,

    // Oscillator 1 & Sub / Noise (16..22)
    osc1Mode,
    osc1Wave,
    hyperSpread,
    osc1Shape,
    subLevel,
    subShape,
    noiseLevel,

    // Oscillator 2 & Cross-Modulation (23..30)
    osc2Mode,
    osc2Wave,
    osc2Semi,
    osc2Fine,
    oscBalance,
    syncAmount,
    fmAmount,
    ringMod,

    // Dual Filters & Inter-Filter ADAA Saturation (31..41)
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

    // Envelopes (42..49)
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    filtAttack,
    filtDecay,
    filtSustain,
    filtRelease,

    // Dual LFOs (50..57)
    lfo1Shape,
    lfo1Rate,
    lfo1Dest,
    lfo1Amt,
    lfo2Shape,
    lfo2Rate,
    lfo2Dest,
    lfo2Amt,

    // Master FX Rack (58..64)
    phaserMix,
    phaserRate,
    chorusMix,
    delayMix,
    delayTime,
    reverbMix,
    reverbDecay,

    // Playability, Quality & Master Output (65..71)
    playMode,
    glide,
    bendRange,
    octave,
    quality,
    outputGain,
    monoSubHz,

    count
};

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);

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
        return {ParamId::count, 1.0};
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
    // Setup choices are not automatable: Live shows an empty device panel past 64 automatable parameters.
    bool automatable = true;
};

extern const std::array<ParamSpec, kParamCount> kParams;
struct Params;
inline constexpr std::size_t kMaxAutomatable = 64;

inline const ParamSpec& spec(ParamId id) noexcept VL_NONBLOCKING { return kParams[static_cast<std::size_t>(id)]; }

std::optional<ParamId> findParam(std::string_view key) noexcept;

float clampToRange(const ParamSpec& s, float real) noexcept VL_NONBLOCKING;
float toNormalised(const ParamSpec& s, float real) noexcept VL_NONBLOCKING;
float fromNormalised(const ParamSpec& s, float norm) noexcept VL_NONBLOCKING;
std::string formatValue(const ParamSpec& s, float real);
// A typed value, read the way formatValue writes it ("2.4k", "350 ms", "-3 dB", "40%", "On", a choice's
// name; for an LFO's rate also a note value, "1/8"). Clamped to the range; nothing if it cannot be read.
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

// An LFO rate as the instrument shows it: the note value it plays when the LFO is tempo-synced, else in Hz.
// parseValueText reads both forms back.
std::string formatLfoRate(float rateHz, bool synced);
// Whether a rate control's LFO is tempo-synced in `params` (false for any other parameter).
bool rateIsSynced(ParamId rate, const Params& params) noexcept;

struct Params {
    std::array<float, kParamCount> values{};

    Params() noexcept { resetToDefaults(); }

    void resetToDefaults() noexcept VL_NONBLOCKING {
        for (std::size_t i = 0; i < kParamCount; ++i)
            values[i] = kParams[i].def;
    }

    float& operator[](ParamId id) noexcept VL_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    float operator[](ParamId id) const noexcept VL_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }

    bool flag(ParamId id) const noexcept VL_NONBLOCKING { return values[static_cast<std::size_t>(id)] >= 0.5f; }
    int choice(ParamId id) const noexcept VL_NONBLOCKING {
        const auto& s = spec(id);
        const int n = static_cast<int>(s.choices.size());
        if (n <= 0)
            return 0;
        const int v = static_cast<int>(std::lround(values[static_cast<std::size_t>(id)]));
        return v < 0 ? 0 : (v >= n ? n - 1 : v);
    }
};

} // namespace vl
