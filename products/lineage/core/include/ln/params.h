// SPDX-License-Identifier: AGPL-3.0-or-later
// Lineage 2.0 parameter table: single source of truth for the engine, JUCE host parameters,
// studio kit UI, modulation destinations, and preset JSON.
#pragma once

#include <hba/core/modulation.h>
#include <hba/dsp/lane_math.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ln {

enum class ParamId : std::uint8_t {
    // Bank 1: eight assignable macros first so hosts and controllers map them to Bank 1.
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 2: Main Sculpt & Strata mix
    filt1Hz,
    filt1Res,
    drive,
    tone,
    filt2Hz,
    filt2Res,
    genMix,
    subLevel,

    // Bank 3: Core, Sub & Motion master
    unison,
    detune,
    subWarmth,
    subSplit,
    subPhase,
    asym,
    filt1Keytrack,
    motion,

    // Bank 4: Strata playback & post-sculpt
    strataPos,
    strataSpan,
    strataPitch,
    strataFine,
    strataFade,
    postDrive,
    postTone,
    strataSplit,

    // Bank 5: Space, glide & amp ADSR
    disperse,
    density,
    width,
    glide,
    attack,
    decay,
    sustain,
    release,

    // Bank 6: XY Performance Pad, core/filter/shaper models & output
    padX,
    padY,
    padProgram,
    coreMode,
    filt1Mode,
    driveType,
    filt2Mode,
    outputGain,

    // Bank 7: Strata routing, dynamics & ceiling
    strataDir,
    strataBlend,
    strataRoute,
    strataKeytrack,
    printBars,
    ampVelocity,
    limit,
    ceiling,

    // Bank 8: Granular Freeze engine
    grainLen,
    grainOverlap,
    grainStretch,
    grainShape,
    grainSpray,
    grainReverse,
    grainSpread,
    grainSync,

    // Non-automatable performance/voicing/host controls
    padTouch,
    padHold,
    droneNote,
    playMode,
    glideMode,
    bendRange,
    octave,
    quality,

    // Six unified modulators (musical time, feel, stepped Speed, swing, shape banks, envelopes)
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
    mod1Speed,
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
    mod2Speed,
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
    mod3Speed,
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
    mod4Speed,
    mod4Swing,

    mod5On,
    mod5Rate,
    mod5Phase,
    mod5Depth,
    mod5Shape,
    mod5Follow,
    mod5Ratio,
    mod5Mode,
    mod5Hz,
    mod5Sustain,
    mod5Loop,
    mod5Feel,
    mod5Speed,
    mod5Swing,

    mod6On,
    mod6Rate,
    mod6Phase,
    mod6Depth,
    mod6Shape,
    mod6Follow,
    mod6Ratio,
    mod6Mode,
    mod6Hz,
    mod6Sustain,
    mod6Loop,
    mod6Feel,
    mod6Speed,
    mod6Swing,

    count
};

inline constexpr int kParamCount = static_cast<int>(ParamId::count);
inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 6;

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

constexpr ParamId modParam(int mod, ModField field) {
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + mod * kModFieldCount + static_cast<int>(field));
}
constexpr ParamId macroParam(int macro) { return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + macro); }

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Unit : std::uint8_t { none, percent, ms, cents, degrees, dB, hz, semitones, speed, multiplier };
// How a route moves a parameter: the shared matrix's scales (hba/core/modulation.h).
using hba::core::ModScale;

struct ParamSpec {
    std::string_view key;
    std::string_view name;
    ParamKind kind = ParamKind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    Unit unit = Unit::none;
    float skew = 1.0f; // 0.0f = logarithmic
    std::span<const std::string_view> choices = {};
    bool automatable = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f; // 0 = default (2 oct for log, half-range for linear)
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
};

enum class CoreMode : std::uint8_t {
    analogReese = 0,
    hyperSaw = 1,
    pulseReese = 2,
    softSync = 3,
    hardSync = 4,
    tzfm = 5,
    subFold = 6,
    virusGrain = 7
};

enum class Filt1Mode : std::uint8_t {
    lp24 = 0,
    postPole1 = 1,
    variSlope = 2,
    stagger5 = 3,
    bp12 = 4,
    notch = 5,
    formant = 6,
    comb = 7,
    freqShift = 8
};

enum class DriveType : std::uint8_t {
    tube = 0,
    fold = 1,
    buchla = 2,
    sine = 3,
    clip = 4,
    parabolic = 5,
    asymSoft = 6,
    asymTube = 7,
    wrap = 8,
    rectifier = 9,
    bounce = 10,
    curry = 11,
    chili = 12,
    rateFollow = 13
};

enum class Filt2Mode : std::uint8_t { dualNotch = 0, notch = 1, lp12 = 2, bp12 = 3, phaser = 4, peak = 5 };

enum class StrataDir : std::uint8_t { forward = 0, reverse = 1, pingPong = 2, scrub = 3, freeze = 4 };
enum class StrataBlend : std::uint8_t { full = 0, hiStrata = 1, loStrata = 2 };
enum class StrataRoute : std::uint8_t { parallel = 0, resculpt = 1 };
enum class PadProgram : std::uint8_t { sculpt = 0, reese = 1, strata = 2, disperse = 3, abyss = 4 };
enum class PlayMode : std::uint8_t { mono = 0, legato = 1, poly4 = 2 };
enum class GlideMode : std::uint8_t { always = 0, legato = 1 };

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

inline constexpr int kPadProgramCount = 5;

struct PadCaptions {
    std::string_view xLabel;
    std::string_view yLabel;
    std::string_view subtitle;
};

constexpr PadCaptions padCaptions(PadProgram p) {
    switch (p) {
    case PadProgram::sculpt:
        return {"Filter Sweep", "Drive & Bite", "Filter 1 & 2 terrain · ADAA2 drive"};
    case PadProgram::reese:
        return {"Detune & Tone", "Notch & Width", "7-voice detuned plasma · stereo spread"};
    case PadProgram::strata:
        return {"Strata Pos", "Gen Mix & Span", "Multi-gen resample window & scrub"};
    case PadProgram::disperse:
        return {"Phase Cutoff", "Disperse & Glue", "6-stage allpass smear · 3-band density"};
    case PadProgram::abyss:
        return {"Sub Warmth", "Deep Lowpass", "Phase-locked mono sub · harmonic halo"};
    }
    return {"Filter Sweep", "Drive & Bite", ""};
}

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 8> coreMode{
    "Analog Reese", "Saw Stack", "Pulse Reese", "Soft Sync", "Hard Sync", "TZFM", "Sub Fold", "Formant Grain",
};
inline constexpr std::array<std::string_view, 9> filt1Mode{
    "LP 24", "Post-P1", "VariSlope", "Stagger 5", "BP 12", "Notch", "Formant", "Comb", "FreqShift",
};
inline constexpr std::array<std::string_view, 14> driveType{
    "Tube",      "Fold", "West Fold", "Sine",   "Clip",      "Parabolic",  "Asym Soft",
    "Asym Tube", "Wrap", "Rectifier", "Bounce", "Mid Drive", "Metal Fuzz", "Key Crush",
};
inline constexpr std::array<std::string_view, 6> filt2Mode{
    "Dual Notch", "Notch", "LP 12", "BP 12", "Phaser 12", "Peak",
};
inline constexpr std::array<std::string_view, 5> strataDir{"Forward", "Reverse", "Ping-Pong", "Scrub", "Freeze"};
inline constexpr std::array<std::string_view, 3> strataBlend{"Full", "Hi-Strata", "Lo-Strata"};
inline constexpr std::array<std::string_view, 2> strataRoute{"Parallel", "Re-Sculpt"};
inline constexpr std::array<std::string_view, 3> printBars{"1 bar", "2 bars", "4 bars"};
inline constexpr std::array<std::string_view, 5> padProgram{"Sculpt", "Reese", "Strata", "Disperse", "Abyss"};
inline constexpr std::array<std::string_view, 12> droneNote{
    "C1", "C#1", "D1", "D#1", "E1", "F1", "F#1", "G1", "G#1", "A1", "A#1", "B1",
};
inline constexpr std::array<std::string_view, 3> playMode{"Mono", "Legato", "Poly 4"};
inline constexpr std::array<std::string_view, 2> glideMode{"Always", "Legato"};
inline constexpr std::array<std::string_view, 4> bendRange{"±2 st", "±7 st", "±12 st", "±24 st"};
inline constexpr std::array<std::string_view, 4> octave{"-2 oct", "-1 oct", "0 oct", "+1 oct"};
inline constexpr std::array<std::string_view, 3> quality{"2×", "4×", "8×"};

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, 7> modFollow{
    "Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6",
};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;
inline constexpr std::array<int, 3> kPrintBarCounts{1, 2, 4};
inline constexpr std::array<int, 4> kOctaveSemitones{-24, -12, 0, 12};
inline constexpr std::array<int, 4> kBendSemitones{2, 7, 12, 24};
inline constexpr std::array<int, 3> kQualityFactors{2, 4, 8};

namespace detail {
constexpr ParamSpec toggle(std::string_view key, std::string_view name, bool def, bool automatable = true) {
    return {key,        name, ParamKind::toggle, 0.0f,        1.0f,           def ? 1.0f : 0.0f,
            Unit::none, 1.0f, choices::offOn,    automatable, ModScale::none, 0.0f};
}
constexpr ParamSpec choice(std::string_view key, std::string_view name, std::span<const std::string_view> labels,
                           int def, bool automatable = true) {
    return {key,
            name,
            ParamKind::choice,
            0.0f,
            static_cast<float>(labels.size() - 1),
            static_cast<float>(def),
            Unit::none,
            1.0f,
            labels,
            automatable,
            ModScale::none,
            0.0f};
}
constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}
} // namespace detail

#define LN_MOD_SPECS(N, ON, RATE, PHASE, DEPTH, SHAPE, FOLLOW, RATIO, MODE, HZ)                                        \
    detail::toggle("mod" #N "On", "Mod " #N " On", ON, false),                                                         \
        detail::choice("mod" #N "Rate", "Mod " #N " Length", choices::modRate, RATE, false),                           \
        {"mod" #N "Phase",                                                                                             \
         "Mod " #N " Phase",                                                                                           \
         ParamKind::continuous,                                                                                        \
         0.0f,                                                                                                         \
         360.0f,                                                                                                       \
         PHASE,                                                                                                        \
         Unit::degrees,                                                                                                \
         1.0f,                                                                                                         \
         {},                                                                                                           \
         false,                                                                                                        \
         ModScale::wrap,                                                                                               \
         180.0f},                                                                                                      \
        {"mod" #N "Depth",                                                                                             \
         "Mod " #N " Depth",                                                                                           \
         ParamKind::continuous,                                                                                        \
         0.0f,                                                                                                         \
         1.0f,                                                                                                         \
         DEPTH,                                                                                                        \
         Unit::percent,                                                                                                \
         1.0f,                                                                                                         \
         {},                                                                                                           \
         false,                                                                                                        \
         ModScale::linear,                                                                                             \
         1.0f},                                                                                                        \
        detail::choice("mod" #N "Shape", "Mod " #N " Shape", choices::modShape, SHAPE, false),                         \
        detail::choice("mod" #N "Follow", "Mod " #N " Follow", choices::modFollow, FOLLOW, false),                     \
        detail::choice("mod" #N "Ratio", "Mod " #N " Ratio", choices::modRatio, RATIO, false),                         \
        detail::choice("mod" #N "Mode", "Mod " #N " Mode", choices::modMode, MODE, false),                             \
        {"mod" #N "Hz",                                                                                                \
         "Mod " #N " Rate",                                                                                            \
         ParamKind::continuous,                                                                                        \
         hba::dsp::kLaneFloorHz,                                                                                       \
         hba::dsp::kLaneMaxHz,                                                                                         \
         HZ,                                                                                                           \
         Unit::hz,                                                                                                     \
         0.0f,                                                                                                         \
         {},                                                                                                           \
         false,                                                                                                        \
         ModScale::octaves,                                                                                            \
         2.0f},                                                                                                        \
        {"mod" #N "Sustain",                                                                                           \
         "Mod " #N " Sustain",                                                                                         \
         ParamKind::continuous,                                                                                        \
         0.0f,                                                                                                         \
         1.0f,                                                                                                         \
         1.0f,                                                                                                         \
         Unit::percent,                                                                                                \
         1.0f,                                                                                                         \
         {},                                                                                                           \
         false,                                                                                                        \
         ModScale::linear,                                                                                             \
         0.5f},                                                                                                        \
        detail::toggle("mod" #N "Loop", "Mod " #N " Loop", false, false),                                              \
        detail::choice("mod" #N "Feel", "Mod " #N " Feel", choices::modFeel, 0, false),                                \
        {"mod" #N "Speed",                                                                                             \
         "Mod " #N " Speed",                                                                                           \
         ParamKind::continuous,                                                                                        \
         hba::dsp::kLaneSpeedMin,                                                                                      \
         hba::dsp::kLaneSpeedMax,                                                                                      \
         1.0f,                                                                                                         \
         Unit::speed,                                                                                                  \
         0.0f,                                                                                                         \
         {},                                                                                                           \
         false,                                                                                                        \
         ModScale::octaves,                                                                                            \
         2.0f},                                                                                                        \
        {"mod" #N "Swing",                                                                                             \
         "Mod " #N " Swing",                                                                                           \
         ParamKind::continuous,                                                                                        \
         hba::dsp::kLaneSwingMin,                                                                                      \
         hba::dsp::kLaneSwingMax,                                                                                      \
         0.5f,                                                                                                         \
         Unit::percent,                                                                                                \
         1.0f,                                                                                                         \
         {},                                                                                                           \
         false,                                                                                                        \
         ModScale::linear,                                                                                             \
         0.25f}

// Mutate (detail::mutates) varies the core, its filters and drive, the post-sculpt, the space, the envelope and the
// freeze's grains. It leaves alone the macros, the print and its strata (Mutate measures the print as it is), the sub's
// level, split and phase, the XY pad, the models, the modulators, the voicing and the output.
inline constexpr std::array<ParamSpec, kParamCount> kParams{{
    {"macro1", "Macro 1", ParamKind::continuous, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},
    {"macro2", "Macro 2", ParamKind::continuous, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},
    {"macro3", "Macro 3", ParamKind::continuous, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},
    {"macro4", "Macro 4", ParamKind::continuous, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},
    {"macro5", "Macro 5", ParamKind::continuous, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},
    {"macro6", "Macro 6", ParamKind::continuous, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},
    {"macro7", "Macro 7", ParamKind::continuous, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},
    {"macro8", "Macro 8", ParamKind::continuous, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},

    // Keep the host names "Filter 1" / "Filter 2" for recall parity.
    detail::mutates(0.15f, {"filt1Hz",
                            "Filter 1",
                            ParamKind::continuous,
                            24.0f,
                            18000.0f,
                            960.0f,
                            Unit::hz,
                            0.0f,
                            {},
                            true,
                            ModScale::octaves,
                            3.0f}),
    detail::mutates(0.2f, {"filt1Res",
                           "Filter 1 Res",
                           ParamKind::continuous,
                           0.0f,
                           0.96f,
                           0.32f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.65f}),
    detail::mutates(0.2f, {"drive",
                           "Drive",
                           ParamKind::continuous,
                           0.0f,
                           1.0f,
                           0.36f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.7f}),
    detail::mutates(0.25f, {"tone",
                            "Core Tone",
                            ParamKind::continuous,
                            0.0f,
                            1.0f,
                            0.44f,
                            Unit::percent,
                            1.0f,
                            {},
                            true,
                            ModScale::linear,
                            0.65f}),
    detail::mutates(0.15f, {"filt2Hz",
                            "Filter 2",
                            ParamKind::continuous,
                            55.0f,
                            16000.0f,
                            1750.0f,
                            Unit::hz,
                            0.0f,
                            {},
                            true,
                            ModScale::octaves,
                            3.0f}),
    detail::mutates(0.2f, {"filt2Res",
                           "Filter 2 Res",
                           ParamKind::continuous,
                           0.0f,
                           0.95f,
                           0.50f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.65f}),
    {"genMix",
     "Gen Mix",
     ParamKind::continuous,
     0.0f,
     1.0f,
     0.0f,
     Unit::percent,
     1.0f,
     {},
     true,
     ModScale::linear,
     0.85f},
    {"subLevel",
     "Sub Level",
     ParamKind::continuous,
     0.0f,
     1.0f,
     0.82f,
     Unit::percent,
     1.0f,
     {},
     true,
     ModScale::linear,
     0.5f},

    detail::mutates(0.2f, {"unison",
                           "Unison",
                           ParamKind::continuous,
                           0.0f,
                           1.0f,
                           0.72f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.6f}),
    detail::mutates(0.15f, {"detune",
                            "Detune",
                            ParamKind::continuous,
                            0.0f,
                            80.0f,
                            22.0f,
                            Unit::cents,
                            1.35f,
                            {},
                            true,
                            ModScale::linear,
                            40.0f}),
    detail::mutates(0.2f, {"subWarmth",
                           "Sub Warmth",
                           ParamKind::continuous,
                           0.0f,
                           1.0f,
                           0.32f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.75f}),
    {"subSplit",
     "Sub Split",
     ParamKind::continuous,
     55.0f,
     220.0f,
     105.0f,
     Unit::hz,
     0.0f,
     {},
     true,
     ModScale::octaves,
     1.0f},
    {"subPhase",
     "Sub Phase",
     ParamKind::continuous,
     0.0f,
     360.0f,
     0.0f,
     Unit::degrees,
     1.0f,
     {},
     true,
     ModScale::wrap,
     180.0f},
    detail::mutates(0.2f, {"asym",
                           "Asymmetry",
                           ParamKind::continuous,
                           -1.0f,
                           1.0f,
                           0.18f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           1.0f}),
    detail::mutates(0.15f, {"filt1Keytrack",
                            "Filter 1 Track",
                            ParamKind::continuous,
                            0.0f,
                            1.0f,
                            0.25f,
                            Unit::percent,
                            1.0f,
                            {},
                            true,
                            ModScale::linear,
                            0.5f}),
    detail::mutates(0.2f, {"motion",
                           "Motion",
                           ParamKind::continuous,
                           0.0f,
                           1.0f,
                           0.65f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.6f}),

    {"strataPos",
     "Strata Pos",
     ParamKind::continuous,
     0.0f,
     1.0f,
     0.0f,
     Unit::percent,
     1.0f,
     {},
     true,
     ModScale::linear,
     0.65f},
    {"strataSpan",
     "Strata Span",
     ParamKind::continuous,
     0.05f,
     1.0f,
     0.85f,
     Unit::percent,
     1.0f,
     {},
     true,
     ModScale::linear,
     0.6f},
    {"strataPitch",
     "Strata Pitch",
     ParamKind::continuous,
     -24.0f,
     24.0f,
     0.0f,
     Unit::semitones,
     1.0f,
     {},
     true,
     ModScale::linear,
     12.0f},
    {"strataFine",
     "Strata Fine",
     ParamKind::continuous,
     -100.0f,
     100.0f,
     0.0f,
     Unit::cents,
     1.0f,
     {},
     true,
     ModScale::linear,
     50.0f},
    {"strataFade",
     "Loop Xfade",
     ParamKind::continuous,
     2.0f,
     80.0f,
     18.0f,
     Unit::ms,
     1.5f,
     {},
     true,
     ModScale::linear,
     40.0f},
    detail::mutates(0.2f, {"postDrive",
                           "Post Drive",
                           ParamKind::continuous,
                           0.0f,
                           1.0f,
                           0.16f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.7f}),
    detail::mutates(0.2f, {"postTone",
                           "Post Tone",
                           ParamKind::continuous,
                           -1.0f,
                           1.0f,
                           0.0f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.8f}),
    {"strataSplit",
     "Strata Split",
     ParamKind::continuous,
     140.0f,
     2400.0f,
     460.0f,
     Unit::hz,
     0.0f,
     {},
     true,
     ModScale::octaves,
     1.5f},

    detail::mutates(0.2f, {"disperse",
                           "Disperse",
                           ParamKind::continuous,
                           0.0f,
                           1.0f,
                           0.26f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.75f}),
    detail::mutates(0.2f, {"density",
                           "Density",
                           ParamKind::continuous,
                           0.0f,
                           1.0f,
                           0.40f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.65f}),
    detail::mutates(0.15f, {"width",
                            "Width",
                            ParamKind::continuous,
                            0.0f,
                            1.0f,
                            0.72f,
                            Unit::percent,
                            1.0f,
                            {},
                            true,
                            ModScale::linear,
                            0.6f}),
    {"glide", "Glide", ParamKind::continuous, 0.0f, 500.0f, 38.0f, Unit::ms, 1.8f, {}, true, ModScale::linear, 200.0f},
    detail::mutates(0.15f, {"attack",
                            "Attack",
                            ParamKind::continuous,
                            1.0f,
                            800.0f,
                            4.0f,
                            Unit::ms,
                            2.0f,
                            {},
                            true,
                            ModScale::linear,
                            250.0f}),
    detail::mutates(0.2f, {"decay",
                           "Decay",
                           ParamKind::continuous,
                           10.0f,
                           4000.0f,
                           260.0f,
                           Unit::ms,
                           2.2f,
                           {},
                           true,
                           ModScale::linear,
                           1200.0f}),
    detail::mutates(0.15f, {"sustain",
                            "Sustain",
                            ParamKind::continuous,
                            0.0f,
                            1.0f,
                            0.92f,
                            Unit::percent,
                            1.0f,
                            {},
                            true,
                            ModScale::linear,
                            0.5f}),
    detail::mutates(0.2f, {"release",
                           "Release",
                           ParamKind::continuous,
                           10.0f,
                           2500.0f,
                           95.0f,
                           Unit::ms,
                           2.0f,
                           {},
                           true,
                           ModScale::linear,
                           800.0f}),

    {"padX", "Pad X", ParamKind::continuous, 0.0f, 1.0f, 0.5f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},
    {"padY", "Pad Y", ParamKind::continuous, 0.0f, 1.0f, 0.5f, Unit::percent, 1.0f, {}, true, ModScale::none, 0.0f},
    detail::choice("padProgram", "XY World", choices::padProgram, 1, true),
    detail::choice("coreMode", "Core Mode", choices::coreMode, 0, true),
    detail::choice("filt1Mode", "Filter 1 Mode", choices::filt1Mode, 0, true),
    detail::mutates(0.15f, detail::choice("driveType", "Drive Type", choices::driveType, 0, true)),
    detail::choice("filt2Mode", "Filter 2 Mode", choices::filt2Mode, 0, true),
    {"outputGain",
     "Output Gain",
     ParamKind::continuous,
     -18.0f,
     6.0f,
     0.0f,
     Unit::dB,
     1.0f,
     {},
     true,
     ModScale::linear,
     6.0f},

    detail::choice("strataDir", "Strata Dir", choices::strataDir, 2, true),
    detail::choice("strataBlend", "Strata Blend", choices::strataBlend, 0, true),
    detail::choice("strataRoute", "Strata Route", choices::strataRoute, 0, true),
    detail::toggle("strataKeytrack", "Strata Track", true, true),
    detail::choice("printBars", "Print Bars", choices::printBars, 1, true),
    {"ampVelocity",
     "Velocity",
     ParamKind::continuous,
     0.0f,
     1.0f,
     0.55f,
     Unit::percent,
     1.0f,
     {},
     true,
     ModScale::linear,
     0.5f},
    detail::toggle("limit", "Limiter", true, true),
    {"ceiling", "Ceiling", ParamKind::continuous, -6.0f, 0.0f, -0.3f, Unit::dB, 1.0f, {}, true, ModScale::none, 0.0f},

    detail::mutates(0.15f, {"grainLen",
                            "Grain Length",
                            ParamKind::continuous,
                            8.0f,
                            500.0f,
                            85.0f,
                            Unit::ms,
                            0.0f,
                            {},
                            true,
                            ModScale::octaves,
                            2.5f}),
    {"grainOverlap",
     "Grain Overlap",
     ParamKind::continuous,
     0.25f,
     8.0f,
     2.0f,
     Unit::multiplier,
     0.0f,
     {},
     true,
     ModScale::octaves,
     2.5f},
    {"grainStretch",
     "Grain Stretch",
     ParamKind::continuous,
     -2.0f,
     2.0f,
     0.0f,
     Unit::multiplier,
     1.0f,
     {},
     true,
     ModScale::linear,
     2.0f},
    detail::mutates(0.2f, {"grainShape",
                           "Grain Window",
                           ParamKind::continuous,
                           0.0f,
                           1.0f,
                           0.5f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.8f}),
    detail::mutates(0.2f, {"grainSpray",
                           "Grain Spray",
                           ParamKind::continuous,
                           0.0f,
                           1.0f,
                           0.0f,
                           Unit::percent,
                           1.0f,
                           {},
                           true,
                           ModScale::linear,
                           0.85f}),
    {"grainReverse",
     "Grain Reverse",
     ParamKind::continuous,
     0.0f,
     1.0f,
     0.0f,
     Unit::percent,
     1.0f,
     {},
     true,
     ModScale::linear,
     1.0f},
    {"grainSpread",
     "Grain Pan",
     ParamKind::continuous,
     0.0f,
     1.0f,
     0.0f,
     Unit::percent,
     1.0f,
     {},
     true,
     ModScale::linear,
     1.0f},
    detail::toggle("grainSync", "Grain Sync", false, true),

    // Non-automatable performance / voicing / quality controls
    detail::toggle("padTouch", "Pad Touch", false, false),
    detail::toggle("padHold", "Drone Hold", false, false),
    detail::choice("droneNote", "Drone Key", choices::droneNote, 5, false),
    detail::choice("playMode", "Voice", choices::playMode, 0, false),
    detail::choice("glideMode", "Portamento", choices::glideMode, 0, false),
    detail::choice("bendRange", "Bend Range", choices::bendRange, 0, false),
    detail::choice("octave", "Octave", choices::octave, 2, false),
    detail::choice("quality", "Quality", choices::quality, 1, false),

    LN_MOD_SPECS(1, true, 5, 0.0f, 0.35f, 0, 0, 3, 0, 0.50f),
    LN_MOD_SPECS(2, true, 4, 90.0f, 0.45f, 0, 0, 3, 0, 0.35f),
    LN_MOD_SPECS(3, false, 6, 180.0f, 0.25f, 1, 0, 3, 0, 0.80f),
    LN_MOD_SPECS(4, false, 4, 0.0f, 0.35f, 1, 0, 3, 0, 0.40f),
    LN_MOD_SPECS(5, false, 7, 0.0f, 0.30f, 8, 0, 3, 2, 1.20f),
    LN_MOD_SPECS(6, false, 3, 0.0f, 0.25f, 7, 0, 3, 0, 0.20f),
}};

#undef LN_MOD_SPECS

constexpr const ParamSpec& spec(ParamId id) { return kParams[static_cast<std::size_t>(id)]; }

namespace detail {
constexpr int automatableCount() {
    int n = 0;
    for (const auto& p : kParams)
        if (p.automatable)
            ++n;
    return n;
}
constexpr bool tableIsValid() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& p = kParams[i];
        if (p.key.empty() || p.name.empty() || p.min > p.max || p.def < p.min || p.def > p.max)
            return false;
        if (p.kind == ParamKind::continuous && p.skew == 0.0f && p.min <= 0.0f)
            return false;
        if (p.kind != ParamKind::continuous && p.choices.size() != static_cast<std::size_t>(p.max) + 1)
            return false;
        if (p.mod == ModScale::octaves && p.min <= 0.0f)
            return false;
        if (p.modReach < 0.0f)
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (kParams[j].key == p.key)
                return false;
    }
    return true;
}
} // namespace detail

static_assert(detail::tableIsValid(), "Lineage parameter table is inconsistent");
static_assert(detail::automatableCount() == 64 && detail::automatableCount() <= 64 &&
                  detail::automatableCount() % 8 == 0,
              "Lineage automatable parameters must sit in whole banks of 8, <= 64 for Ableton Live");
static_assert(static_cast<int>(ParamId::macro8) == 7 && spec(ParamId::macro8).key == "macro8",
              "the eight macros must occupy Bank 1 (indices 0..7)");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::filt1Hz) == 8 &&
                  static_cast<int>(ParamId::unison) == 16 && static_cast<int>(ParamId::strataPos) == 24 &&
                  static_cast<int>(ParamId::disperse) == 32 && static_cast<int>(ParamId::padX) == 40 &&
                  static_cast<int>(ParamId::strataDir) == 48 && static_cast<int>(ParamId::grainLen) == 56 &&
                  static_cast<int>(ParamId::grainSync) == 63 && static_cast<int>(ParamId::padTouch) == 64,
              "the 64 automatable parameters come first, 8 to a bank, in the order the Bank comments name");
static_assert(spec(ParamId::filt1Hz).key == "filt1Hz" && spec(ParamId::strataSplit).key == "strataSplit" &&
                  spec(ParamId::ceiling).key == "ceiling" && spec(ParamId::grainLen).key == "grainLen" &&
                  spec(ParamId::grainSync).key == "grainSync" && spec(ParamId::quality).key == "quality",
              "kParams order must match ParamId");
static_assert(spec(modParam(0, ModField::on)).key == "mod1On" &&
                  spec(modParam(5, ModField::swing)).key == "mod6Swing" &&
                  spec(modParam(2, ModField::speed)).key == "mod3Speed",
              "modulator block layout");
static_assert(choices::modRate[static_cast<std::size_t>(spec(modParam(0, ModField::rate)).def)] == "1 bar" &&
                  choices::modRate[static_cast<std::size_t>(spec(modParam(1, ModField::rate)).def)] == "2 bars" &&
                  choices::modRate[static_cast<std::size_t>(spec(modParam(2, ModField::rate)).def)] == "1/2" &&
                  choices::modRate[static_cast<std::size_t>(spec(modParam(3, ModField::rate)).def)] == "2 bars" &&
                  choices::modRate[static_cast<std::size_t>(spec(modParam(4, ModField::rate)).def)] == "1/4" &&
                  choices::modRate[static_cast<std::size_t>(spec(modParam(5, ModField::rate)).def)] == "4 bars",
              "default Mod lengths: 1 bar, 2 bars, 1/2, 2 bars, 1/4, 4 bars (kLaneLengthLabels reordered?)");
static_assert(choices::modFollow.size() == static_cast<std::size_t>(kModCount) + 1);
static_assert(choices::modShape.size() == static_cast<std::size_t>(ModShape::adsr) + 1);

struct Params {
    std::array<float, kParamCount> values{};

    constexpr float operator[](ParamId id) const { return values[static_cast<std::size_t>(id)]; }
    constexpr float& operator[](ParamId id) { return values[static_cast<std::size_t>(id)]; }
    constexpr int choice(ParamId id) const { return static_cast<int>((*this)[id] + 0.5f); }
    constexpr bool on(ParamId id) const { return (*this)[id] >= 0.5f; }

    static constexpr Params defaults() {
        Params p;
        for (std::size_t i = 0; i < kParams.size(); ++i)
            p.values[i] = kParams[i].def;
        return p;
    }
};

std::optional<ParamId> findParam(std::string_view key);

float toNormalised(const ParamSpec& spec, float real);
float fromNormalised(const ParamSpec& spec, float normalised);
float clampToRange(const ParamSpec& spec, float real);

std::string formatValue(const ParamSpec& spec, float real);
std::optional<float> parseValueText(const ParamSpec& spec, std::string_view text);

} // namespace ln
