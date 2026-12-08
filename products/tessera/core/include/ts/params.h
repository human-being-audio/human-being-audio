// SPDX-License-Identifier: AGPL-3.0-or-later
// Tessera canonical parameter catalog, enums, scaling, formatting, and orbital math shared by Engine and UI.
#pragma once

#include "ts/nonblocking.h"

#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/control.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ts {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t { macro, terrain, grain, filter, envelopes, halo, voicing, motion, setup };

enum class ParamId : std::uint8_t {
    // Bank 0 (0..7): Performance Macros
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 1 (8..15): 2D Voronoi Terrain & Orbit
    cursorX,
    cursorY,
    radius,
    orbitShape,
    orbitDepth,
    orbitRate,
    pitchLock,
    freeze,

    // Bank 2 (16..23): Extrema-OLA Grain Engine
    grainMode,
    grainSizeMs,
    density,
    smoothness,
    grainPitch,
    shimmer,
    stereoSpread,
    attackSnap,

    // Bank 3 (24..31): Filter, ADAA2 Warmth & Mono Sub Anchor
    filterModel,
    filterCutoff,
    filterRes,
    filterShape,
    filterEnvAmt,
    warmth,
    subLevel,
    subSplitHz,

    // Bank 4 (32..39): Amp & Mod Envelopes
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    envAttack,
    envDecay,
    envSustain,
    envRelease,

    // Bank 5 (40..47): Kronecker 8x8 Diffusion Halo & Output
    haloMix,
    haloDecay,
    haloDamp,
    haloShimmer,
    haloWidth,
    jitter,
    reverseProb,
    outputGain,

    // Bank 6 (48..55): Source, Map Projection, Shimmer Voicing & Motion Speeds
    source,
    mapMode,
    shimmerMode,
    motion,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    // Non-automatable Standard Studio Voicing (hba::kit::Voicing)
    voiceMode,
    glideMode,
    glideMs,
    bendRange,
    octave,
    quality,

    // Non-automatable Setup & Calibration
    filterKeyTrack,
    velSens,
    subOctave,
    subLock,
    cellNorm,
    orbitSync,
    orbitBars,
    limit,
    ceiling,
    touchPlay,

    // Non-automatable 4 Motion Modulators (13 fields each; Speed lives in Bank 6)
    mod1On,
    mod1Rate,
    mod1Phase,
    mod1Depth,
    mod1Shape,
    mod1Follow,
    mod1Ratio,
    mod1Mode,
    mod1Hz,
    mod1Sustain,
    mod1Loop,
    mod1Feel,
    mod1Swing,

    mod2On,
    mod2Rate,
    mod2Phase,
    mod2Depth,
    mod2Shape,
    mod2Follow,
    mod2Ratio,
    mod2Mode,
    mod2Hz,
    mod2Sustain,
    mod2Loop,
    mod2Feel,
    mod2Swing,

    mod3On,
    mod3Rate,
    mod3Phase,
    mod3Depth,
    mod3Shape,
    mod3Follow,
    mod3Ratio,
    mod3Mode,
    mod3Hz,
    mod3Sustain,
    mod3Loop,
    mod3Feel,
    mod3Swing,

    mod4On,
    mod4Rate,
    mod4Phase,
    mod4Depth,
    mod4Shape,
    mod4Follow,
    mod4Ratio,
    mod4Mode,
    mod4Hz,
    mod4Sustain,
    mod4Loop,
    mod4Feel,
    mod4Swing,

    count
};

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);
inline constexpr int kAutomatableCount = 56;
static_assert(kAutomatableCount <= 64, "Live and Push expose at most 64 automatable host parameters");

enum class ModField : std::uint8_t {
    on,
    rate,
    phase,
    depth,
    shape,
    follow,
    ratio,
    mode,
    hz,
    sustain,
    loop,
    feel,
    speed,
    swing
};
inline constexpr int kModFieldCount = 14;
inline constexpr int kModParamStride = 13;

constexpr ParamId modParam(int mod, ModField field) noexcept {
    const int m = std::clamp(mod, 0, kModCount - 1);
    if (field == ModField::speed)
        return static_cast<ParamId>(static_cast<int>(ParamId::mod1Speed) + m);
    const int f = static_cast<int>(field);
    const int index = f < static_cast<int>(ModField::speed) ? f : f - 1;
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + m * kModParamStride + index);
}
constexpr ParamId macroParam(int macro) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}

enum class OrbitShape : std::uint8_t { still = 0, circle = 1, figure8 = 2, drift = 3, pendulum = 4, spiral = 5 };
enum class GrainMode : std::uint8_t { silk = 0, cloud = 1, prism = 2 };
enum class SourceKind : std::uint8_t {
    glassChoir = 0,
    bowedMetal = 1,
    tapeKeys = 2,
    reeseMorph = 3,
    pluckHarp = 4,
    rainFoley = 5,
    userSample = 6,
    count = 7
};
inline constexpr int kBuiltInSourceCount = 6;
enum class MapMode : std::uint8_t { timbre = 0, pitch = 1, time = 2, count = 3 };
enum class ShimmerMode : std::uint8_t { octUp = 0, fifth = 1, octFifth = 2, subDown = 3, choir = 4 };
enum class VoiceMode : std::uint8_t { poly = 0, mono = 1, legato = 2 };
enum class GlideMode : std::uint8_t { always = 0, legato = 1 };
enum class SubOctave : std::uint8_t { down = 0, unison = 1, up = 2 };

inline constexpr int kFilterModelCount = hba::dsp::kFilterModelCount;
constexpr hba::dsp::FilterModel filterModelAt(int choice) noexcept {
    return static_cast<hba::dsp::FilterModel>(std::clamp(choice, 0, kFilterModelCount - 1));
}

struct ParamSpec {
    ParamId id{};
    std::string_view key;
    std::string_view name;
    ParamKind kind = ParamKind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    Unit unit = Unit::none;
    float skew = 1.0f; // 0 = logarithmic
    std::span<const std::string_view> choices{};
    bool automatable = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    float mutate = 0.0f;
    Section section = Section::terrain;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 6> orbitShape{"Still", "Circle",   "Figure-8",
                                                            "Drift", "Pendulum", "Spiral"};
inline constexpr std::array<std::string_view, 3> grainMode{"Silk", "Cloud", "Prism"};
inline constexpr std::array<std::string_view, kFilterModelCount> filterModel = [] {
    std::array<std::string_view, kFilterModelCount> names{};
    for (int i = 0; i < kFilterModelCount; ++i)
        names[static_cast<std::size_t>(i)] = hba::dsp::filterInfo(filterModelAt(i)).name;
    return names;
}();
inline constexpr std::array<std::string_view, 7> source{"Glass Choir", "Bowed Metal",  "Tape Keys",  "Reese Morph",
                                                        "Pluck Harp",  "Rain & Foley", "User Sample"};
inline constexpr std::array<std::string_view, 3> mapMode{"Timbre", "Pitch", "Time"};
inline constexpr std::array<std::string_view, 5> shimmerMode{"Oct +12", "Fifth +7", "Oct + 5th", "Sub -12",
                                                             "Choir \xc2\xb1"
                                                             "12"};
inline constexpr std::array<std::string_view, 3> voiceMode{"Poly", "Mono", "Legato"};
inline constexpr std::array<std::string_view, 2> glideMode{"Always", "Legato"};
inline constexpr std::array<std::string_view, 5> bendRange{"\xc2\xb1"
                                                           "2 st",
                                                           "\xc2\xb1"
                                                           "7 st",
                                                           "\xc2\xb1"
                                                           "12 st",
                                                           "\xc2\xb1"
                                                           "24 st",
                                                           "\xc2\xb1"
                                                           "48 st"};
inline constexpr std::array<std::string_view, 3> quality{"1\xc3\x97", "2\xc3\x97", "4\xc3\x97"};
inline constexpr std::array<std::string_view, 3> subOctave{"-1 Oct", "Unison", "+1 Oct"};
inline constexpr std::array<std::string_view, 2> orbitSync{"Free", "Sync"};
inline constexpr std::array<std::string_view, 5> orbitBars{"1/2 Bar", "1 Bar", "2 Bars", "4 Bars", "8 Bars"};

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<int, 3> kQualityFactors{1, 2, 4};
inline constexpr std::array<float, 5> kBendSemitones{2.0f, 7.0f, 12.0f, 24.0f, 48.0f};
inline constexpr std::array<double, 5> kOrbitBarQuarters{2.0, 4.0, 8.0, 16.0, 32.0};
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

// Shared geometric Orbit path offset (dx, dy) in [-0.38, +0.38] evaluated identically by Engine and Voronoi Stage!
struct OrbitPoint {
    double dx = 0.0;
    double dy = 0.0;
};

inline OrbitPoint evaluateOrbit(OrbitShape shape, double phase01, double depth) noexcept TS_NONBLOCKING {
    const double d = std::clamp(std::isfinite(depth) ? depth : 0.0, 0.0, 1.0);
    if (shape == OrbitShape::still || d <= 1.0e-6)
        return {};
    const double p = phase01 - std::floor(phase01);
    const double theta = hba::dsp::kTwoPi * p;
    const double r = 0.34 * d;
    switch (shape) {
    case OrbitShape::circle:
        return {r * std::cos(theta), r * std::sin(theta)};
    case OrbitShape::figure8:
        return {r * std::sin(theta), r * 0.65 * std::sin(2.0 * theta)};
    case OrbitShape::drift:
        // Smooth incommensurate Lissajous cloud wander with zero corners.
        return {r * (0.65 * std::sin(theta) + 0.35 * std::cos(3.0 * theta + 0.7)),
                r * (0.65 * std::cos(2.0 * theta + 0.4) + 0.35 * std::sin(5.0 * theta))};
    case OrbitShape::pendulum:
        return {r * std::sin(theta), r * 0.28 * (1.0 - std::cos(2.0 * theta)) - 0.14 * r};
    case OrbitShape::spiral: {
        const double breathe = 0.35 + 0.65 * (0.5 - 0.5 * std::cos(theta));
        return {r * breathe * std::cos(3.0 * theta), r * breathe * std::sin(3.0 * theta)};
    }
    case OrbitShape::still:
    default:
        return {};
    }
}

namespace detail {

constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}

constexpr ParamSpec macro(ParamId id, std::string_view key, std::string_view name) {
    return {.id = id,
            .key = key,
            .name = name,
            .unit = Unit::percent,
            .automatable = true,
            .mod = ModScale::none,
            .section = Section::macro};
}

constexpr ParamSpec pct(ParamId id, std::string_view key, std::string_view name, float def, Section sec,
                        float mut = 0.0f, float reach = 0.0f, bool autoFlag = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .def = def,
            .unit = Unit::percent,
            .automatable = autoFlag,
            .modReach = reach,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec bip(ParamId id, std::string_view key, std::string_view name, float def, Section sec,
                        float mut = 0.0f, float reach = 0.0f, bool autoFlag = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = -1.0f,
            .max = 1.0f,
            .def = def,
            .unit = Unit::percent,
            .automatable = autoFlag,
            .modReach = reach,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec rng(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                        Unit unit, float skew, Section sec, float mut = 0.0f, float reach = 0.0f, bool autoFlag = true,
                        ModScale mod = ModScale::automatic) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = min,
            .max = max,
            .def = def,
            .unit = unit,
            .skew = skew,
            .automatable = autoFlag,
            .mod = mod,
            .modReach = reach,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec ch(ParamId id, std::string_view key, std::string_view name, std::span<const std::string_view> list,
                       int defIdx, Section sec, float mut = 0.0f, bool autoFlag = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::choice,
            .min = 0.0f,
            .max = static_cast<float>(list.size() - 1u),
            .def = static_cast<float>(defIdx),
            .choices = list,
            .automatable = autoFlag,
            .mod = ModScale::none,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec tog(ParamId id, std::string_view key, std::string_view name, bool defOn, Section sec,
                        bool autoFlag = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .min = 0.0f,
            .max = 1.0f,
            .def = defOn ? 1.0f : 0.0f,
            .choices = choices::offOn,
            .automatable = autoFlag,
            .mod = ModScale::none,
            .section = sec};
}

} // namespace detail

#define TS_MOD_SPECS(N, ON_DEF, RATE_DEF, SHAPE_DEF)                                                                   \
    detail::tog(ParamId::mod##N##On, "mod" #N "On", "Mod " #N " On", ON_DEF, Section::motion, false),                  \
        detail::ch(ParamId::mod##N##Rate, "mod" #N "Rate", "Mod " #N " Length", choices::modRate, RATE_DEF,            \
                   Section::motion, 0.0f, false),                                                                      \
        detail::rng(ParamId::mod##N##Phase, "mod" #N "Phase", "Mod " #N " Phase", 0.0f, 360.0f, 0.0f, Unit::degrees,   \
                    1.0f, Section::motion, 0.0f, 180.0f, false),                                                       \
        detail::pct(ParamId::mod##N##Depth, "mod" #N "Depth", "Mod " #N " Depth", 1.0f, Section::motion, 0.0f, 1.0f,   \
                    false),                                                                                            \
        detail::ch(ParamId::mod##N##Shape, "mod" #N "Shape", "Mod " #N " Shape", choices::modShape, SHAPE_DEF,         \
                   Section::motion, 0.0f, false),                                                                      \
        detail::ch(ParamId::mod##N##Follow, "mod" #N "Follow", "Mod " #N " Follow", choices::modFollow, 0,             \
                   Section::motion, 0.0f, false),                                                                      \
        detail::ch(ParamId::mod##N##Ratio, "mod" #N "Ratio", "Mod " #N " Ratio", choices::modRatio, 4,                 \
                   Section::motion, 0.0f, false),                                                                      \
        detail::ch(ParamId::mod##N##Mode, "mod" #N "Mode", "Mod " #N " Mode", choices::modMode, 0, Section::motion,    \
                   0.0f, false),                                                                                       \
        detail::rng(ParamId::mod##N##Hz, "mod" #N "Hz", "Mod " #N " Rate", hba::dsp::kLaneMinHz, hba::dsp::kLaneMaxHz, \
                    hba::dsp::kLaneDefaultHz, Unit::hz, 0.0f, Section::motion, 0.0f, 2.0f, false),                     \
        detail::pct(ParamId::mod##N##Sustain, "mod" #N "Sustain", "Mod " #N " Sustain", 1.0f, Section::motion, 0.0f,   \
                    0.5f, false),                                                                                      \
        detail::tog(ParamId::mod##N##Loop, "mod" #N "Loop", "Mod " #N " Loop", false, Section::motion, false),         \
        detail::ch(ParamId::mod##N##Feel, "mod" #N "Feel", "Mod " #N " Feel", choices::modFeel, 0, Section::motion,    \
                   0.0f, false),                                                                                       \
        detail::rng(ParamId::mod##N##Swing, "mod" #N "Swing", "Mod " #N " Swing", hba::dsp::kLaneSwingMin,             \
                    hba::dsp::kLaneSwingMax, 0.5f, Unit::percent, 1.0f, Section::motion, 0.0f, 0.25f, false)

inline constexpr std::array<ParamSpec, kParamCount> kParams{{
    // Bank 0 (0..7)
    detail::macro(ParamId::macro1, "macro1", "Macro 1"),
    detail::macro(ParamId::macro2, "macro2", "Macro 2"),
    detail::macro(ParamId::macro3, "macro3", "Macro 3"),
    detail::macro(ParamId::macro4, "macro4", "Macro 4"),
    detail::macro(ParamId::macro5, "macro5", "Macro 5"),
    detail::macro(ParamId::macro6, "macro6", "Macro 6"),
    detail::macro(ParamId::macro7, "macro7", "Macro 7"),
    detail::macro(ParamId::macro8, "macro8", "Macro 8"),

    // Bank 1 (8..15): 2D Voronoi Terrain
    detail::mutates(0.50f, detail::pct(ParamId::cursorX, "cursorX", "Terrain X", 0.42f, Section::terrain, 0.0f, 0.85f)),
    detail::mutates(0.50f, detail::pct(ParamId::cursorY, "cursorY", "Terrain Y", 0.45f, Section::terrain, 0.0f, 0.85f)),
    detail::rng(ParamId::radius, "radius", "Radius", 0.02f, 0.60f, 0.16f, Unit::percent, 1.0f, Section::terrain, 0.40f,
                0.45f),
    detail::ch(ParamId::orbitShape, "orbitShape", "Orbit Shape", choices::orbitShape, 1, Section::terrain, 0.35f),
    detail::pct(ParamId::orbitDepth, "orbitDepth", "Orbit Depth", 0.22f, Section::terrain, 0.40f, 0.80f),
    detail::rng(ParamId::orbitRate, "orbitRate", "Orbit Rate", 0.04f, 4.0f, 0.25f, Unit::hz, 0.0f, Section::terrain,
                0.35f, 2.5f),
    detail::pct(ParamId::pitchLock, "pitchLock", "Pitch Lock", 0.92f, Section::terrain, 0.15f, 1.0f),
    detail::tog(ParamId::freeze, "freeze", "Freeze", false, Section::terrain),

    // Bank 2 (16..23): Extrema-OLA Grain Engine
    detail::ch(ParamId::grainMode, "grainMode", "Grain Mode", choices::grainMode, 0, Section::grain, 0.30f),
    detail::rng(ParamId::grainSizeMs, "grainSizeMs", "Grain Size", 18.0f, 360.0f, 115.0f, Unit::ms, 0.0f,
                Section::grain, 0.45f, 2.5f),
    detail::rng(ParamId::density, "density", "Density", 1.0f, 8.0f, 3.5f, Unit::ratio, 1.5f, Section::grain, 0.40f,
                5.0f),
    detail::pct(ParamId::smoothness, "smoothness", "Smoothness", 0.58f, Section::grain, 0.40f, 0.90f),
    detail::rng(ParamId::grainPitch, "grainPitch", "Grain Pitch", -24.0f, 24.0f, 0.0f, Unit::semitones, 1.0f,
                Section::grain, 0.20f, 24.0f),
    detail::pct(ParamId::shimmer, "shimmer", "Shimmer", 0.16f, Section::grain, 0.45f, 0.90f),
    detail::rng(ParamId::stereoSpread, "stereoSpread", "Spread", 0.0f, 2.0f, 1.15f, Unit::percent, 1.0f, Section::grain,
                0.40f, 1.5f),
    detail::pct(ParamId::attackSnap, "attackSnap", "Attack Snap", 0.35f, Section::grain, 0.35f, 0.90f),

    // Bank 3 (24..31): Filter, Warmth & Sub Anchor
    detail::ch(ParamId::filterModel, "filterModel", "Filter Model", choices::filterModel,
               static_cast<int>(hba::dsp::FilterModel::ladder12), Section::filter, 0.25f),
    detail::rng(ParamId::filterCutoff, "filterCutoff", "Cutoff", 20.0f, 18000.0f, 4800.0f, Unit::hz, 0.0f,
                Section::filter, 0.50f, 6.0f),
    detail::pct(ParamId::filterRes, "filterRes", "Resonance", 0.18f, Section::filter, 0.40f, 0.85f),
    detail::pct(ParamId::filterShape, "filterShape", "Filter Shape", 0.0f, Section::filter, 0.35f, 1.0f),
    detail::bip(ParamId::filterEnvAmt, "filterEnvAmt", "Env Amount", 0.28f, Section::filter, 0.40f, 1.5f),
    detail::pct(ParamId::warmth, "warmth", "Warmth", 0.22f, Section::filter, 0.40f, 0.90f),
    detail::pct(ParamId::subLevel, "subLevel", "Sub Anchor", 0.30f, Section::filter, 0.35f, 0.90f),
    detail::rng(ParamId::subSplitHz, "subSplitHz", "Sub Split", 50.0f, 220.0f, 110.0f, Unit::hz, 0.0f, Section::filter,
                0.20f, 1.2f),

    // Bank 4 (32..39): Amp & Mod Envelopes
    detail::rng(ParamId::ampAttack, "ampAttack", "Amp Attack", 1.0f, 4000.0f, 35.0f, Unit::ms, 0.0f, Section::envelopes,
                0.30f, 3.0f),
    detail::rng(ParamId::ampDecay, "ampDecay", "Amp Decay", 10.0f, 6000.0f, 900.0f, Unit::ms, 0.0f, Section::envelopes,
                0.30f, 2.5f),
    detail::pct(ParamId::ampSustain, "ampSustain", "Amp Sustain", 0.85f, Section::envelopes, 0.25f, 0.80f),
    detail::rng(ParamId::ampRelease, "ampRelease", "Amp Release", 10.0f, 8000.0f, 650.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.35f, 3.0f),
    detail::rng(ParamId::envAttack, "envAttack", "Mod Attack", 1.0f, 4000.0f, 60.0f, Unit::ms, 0.0f, Section::envelopes,
                0.30f, 3.0f),
    detail::rng(ParamId::envDecay, "envDecay", "Mod Decay", 10.0f, 6000.0f, 1200.0f, Unit::ms, 0.0f, Section::envelopes,
                0.30f, 2.5f),
    detail::pct(ParamId::envSustain, "envSustain", "Mod Sustain", 0.40f, Section::envelopes, 0.30f, 0.90f),
    detail::rng(ParamId::envRelease, "envRelease", "Mod Release", 10.0f, 8000.0f, 800.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.30f, 3.0f),

    // Bank 5 (40..47): Kronecker 8x8 Diffusion Halo & Output
    detail::pct(ParamId::haloMix, "haloMix", "Halo Mix", 0.24f, Section::halo, 0.40f, 0.90f),
    detail::rng(ParamId::haloDecay, "haloDecay", "Halo Decay", 120.0f, 8000.0f, 1800.0f, Unit::ms, 0.0f, Section::halo,
                0.40f, 2.5f),
    detail::rng(ParamId::haloDamp, "haloDamp", "Halo Damp", 800.0f, 16000.0f, 6800.0f, Unit::hz, 0.0f, Section::halo,
                0.35f, 2.5f),
    detail::pct(ParamId::haloShimmer, "haloShimmer", "Halo Shimmer", 0.14f, Section::halo, 0.35f, 0.90f),
    detail::rng(ParamId::haloWidth, "haloWidth", "Halo Width", 0.0f, 2.0f, 1.20f, Unit::percent, 1.0f, Section::halo,
                0.35f, 1.5f),
    detail::pct(ParamId::jitter, "jitter", "Jitter", 0.15f, Section::grain, 0.35f, 0.90f),
    detail::pct(ParamId::reverseProb, "reverseProb", "Reverse", 0.0f, Section::grain, 0.25f, 1.0f),
    detail::rng(ParamId::outputGain, "outputGain", "Output", -24.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::halo, 0.0f,
                18.0f),

    // Bank 6 (48..55): Source, Map Projection, Shimmer Voicing & Motion Speeds
    detail::ch(ParamId::source, "source", "Source", choices::source, 0, Section::terrain, 0.20f),
    detail::ch(ParamId::mapMode, "mapMode", "Map Projection", choices::mapMode, 0, Section::terrain, 0.0f),
    detail::ch(ParamId::shimmerMode, "shimmerMode", "Shimmer Voice", choices::shimmerMode, 0, Section::grain, 0.30f),
    detail::pct(ParamId::motion, "motion", "Motion", 1.0f, Section::motion, 0.0f, 1.0f),
    detail::rng(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f),
    detail::rng(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f),
    detail::rng(ParamId::mod3Speed, "mod3Speed", "Mod 3 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f),
    detail::rng(ParamId::mod4Speed, "mod4Speed", "Mod 4 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f),

    // Non-automatable Standard Studio Voicing
    detail::ch(ParamId::voiceMode, "voiceMode", "Voice", choices::voiceMode, 0, Section::voicing, 0.0f, false),
    detail::ch(ParamId::glideMode, "glideMode", "Portamento", choices::glideMode, 1, Section::voicing, 0.0f, false),
    detail::rng(ParamId::glideMs, "glideMs", "Glide", 0.0f, 500.0f, 18.0f, Unit::ms, 2.5f, Section::voicing, 0.0f,
                250.0f, false),
    detail::ch(ParamId::bendRange, "bendRange", "Bend", choices::bendRange, 0, Section::voicing, 0.0f, false),
    detail::rng(ParamId::octave, "octave", "Octave", -2.0f, 2.0f, 0.0f, Unit::none, 1.0f, Section::voicing, 0.0f, 0.0f,
                false, ModScale::none),
    detail::ch(ParamId::quality, "quality", "Quality", choices::quality, 0, Section::voicing, 0.0f, false),

    // Non-automatable Setup & Calibration
    detail::pct(ParamId::filterKeyTrack, "filterKeyTrack", "Key Track", 0.35f, Section::filter, 0.0f, 1.0f, false),
    detail::pct(ParamId::velSens, "velSens", "Velocity", 0.45f, Section::envelopes, 0.0f, 1.0f, false),
    detail::ch(ParamId::subOctave, "subOctave", "Sub Octave", choices::subOctave, 0, Section::filter, 0.0f, false),
    detail::tog(ParamId::subLock, "subLock", "Mono Sub Lock", true, Section::filter, false),
    detail::pct(ParamId::cellNorm, "cellNorm", "Cell Level", 0.72f, Section::terrain, 0.0f, 1.0f, false),
    detail::ch(ParamId::orbitSync, "orbitSync", "Orbit Clock", choices::orbitSync, 0, Section::terrain, 0.0f, false),
    detail::ch(ParamId::orbitBars, "orbitBars", "Orbit Length", choices::orbitBars, 2, Section::terrain, 0.0f, false),
    detail::tog(ParamId::limit, "limit", "Limiter", true, Section::halo, false),
    detail::rng(ParamId::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.5f, Unit::dB, 1.0f, Section::halo, 0.0f, 0.0f,
                false, ModScale::none),
    detail::tog(ParamId::touchPlay, "touchPlay", "Touch Play", true, Section::setup, false),

    // Non-automatable 4 Motion Modulators
    TS_MOD_SPECS(1, true, 5, 0),
    TS_MOD_SPECS(2, false, 7, 1),
    TS_MOD_SPECS(3, false, 6, 7),
    TS_MOD_SPECS(4, false, 8, 8),
}};

#undef TS_MOD_SPECS

static_assert(
    [] {
        int n = 0;
        for (std::size_t i = 0; i < kParamCount; ++i) {
            if (static_cast<std::size_t>(kParams[i].id) != i)
                return false;
            if (kParams[i].automatable)
                ++n;
        }
        return n == kAutomatableCount;
    }(),
    "kParams order and kAutomatableCount must match");

constexpr const ParamSpec& specOf(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }

inline float toNormalized(const ParamSpec& spec, float real) noexcept TS_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, spec.min, spec.max, spec.def, spec.skew,
                                          spec.kind == ParamKind::continuous && spec.id != ParamId::octave);
}
inline float fromNormalized(const ParamSpec& spec, float norm) noexcept TS_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, spec.min, spec.max, spec.def, spec.skew,
                                            spec.kind == ParamKind::continuous && spec.id != ParamId::octave);
}
inline float clampValue(const ParamSpec& spec, float real) noexcept TS_NONBLOCKING {
    if (!std::isfinite(real))
        return spec.def;
    const float clamped = std::clamp(real, spec.min, spec.max);
    if (spec.kind != ParamKind::continuous || spec.id == ParamId::octave)
        return std::round(clamped);
    return clamped;
}

struct Params {
    std::array<float, kParamCount> values{};

    Params() noexcept {
        for (std::size_t i = 0; i < kParamCount; ++i)
            values[i] = kParams[i].def;
    }

    float& operator[](ParamId id) noexcept TS_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    float operator[](ParamId id) const noexcept TS_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    bool on(ParamId id) const noexcept TS_NONBLOCKING { return (*this)[id] >= 0.5f; }
    int choice(ParamId id) const noexcept TS_NONBLOCKING {
        const auto& s = specOf(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), 0,
                          std::max(0, static_cast<int>(s.choices.size()) - 1));
    }
};

std::string formatValue(const ParamSpec& spec, float real);
std::optional<float> parseValue(const ParamSpec& spec, std::string_view text);
std::optional<ParamId> findParam(std::string_view key);

} // namespace ts
