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

// 8-Slot Visual Modulation Matrix (persisted in state/presets while keeping <= 64 DAW params)
inline constexpr int kModSlotCount = 8;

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
    count = 10,
};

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
    count = 14,
};

struct ModSlot {
    ModSource source = ModSource::off;
    ModDest dest = ModDest::cutoff1;
    float amount = 0.0f; // [-1.0, +1.0]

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
    // Bank 1 (0..7): Primary DAW / hardware controller macros
    cutoff1 = 0,
    res1,
    drive,
    filterBalance,
    cutoff2,
    hyperDetune,
    hyperDensity,
    wtMorph,

    // Oscillator 1 & Sub / Noise (8..14)
    osc1Mode,
    osc1Wave,
    hyperSpread,
    osc1Shape,
    subLevel,
    subShape,
    noiseLevel,

    // Oscillator 2 & Cross-Modulation (15..22)
    osc2Mode,
    osc2Wave,
    osc2Semi,
    osc2Fine,
    oscBalance,
    syncAmount,
    fmAmount,
    ringMod,

    // Dual Filters & Inter-Filter ADAA Saturation (23..33)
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

    // Envelopes (34..41)
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    filtAttack,
    filtDecay,
    filtSustain,
    filtRelease,

    // Dual LFOs (42..49)
    lfo1Shape,
    lfo1Rate,
    lfo1Dest,
    lfo1Amt,
    lfo2Shape,
    lfo2Rate,
    lfo2Dest,
    lfo2Amt,

    // Master FX Rack (50..56)
    phaserMix,
    phaserRate,
    chorusMix,
    delayMix,
    delayTime,
    reverbMix,
    reverbDecay,

    // Playability, Quality & Master Output (57..63)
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
    bool automatable = true;
};

extern const std::array<ParamSpec, kParamCount> kParams;

inline const ParamSpec& spec(ParamId id) noexcept VL_NONBLOCKING { return kParams[static_cast<std::size_t>(id)]; }

std::optional<ParamId> findParam(std::string_view key) noexcept;

float clampToRange(const ParamSpec& s, float real) noexcept VL_NONBLOCKING;
float toNormalised(const ParamSpec& s, float real) noexcept VL_NONBLOCKING;
float fromNormalised(const ParamSpec& s, float norm) noexcept VL_NONBLOCKING;
std::string formatValue(const ParamSpec& s, float real);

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
