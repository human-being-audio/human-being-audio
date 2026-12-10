// SPDX-License-Identifier: AGPL-3.0-or-later
// The parameter table. The engine's Params, the plugin's host parameters, the interface's labels and the
// modulation destinations all derive from it, so a parameter is defined exactly once.
#pragma once

#include "tf/vocal_tract_law.h"

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/dsp/lane_math.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace tf {

enum class ParamId : std::uint8_t {
    // The eight assignable macros come first: hosts and controllers map a plugin's first eight parameters to bank 1.
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,
    // Expressive Hero X/Y Vocal-Tone Field (first-class DAW-automatable performance axes & Matrix sources).
    morphX,
    morphY,
    // Primary performance & voicing controls.
    coupling,
    beat,
    cutoff,
    tract,
    warp,
    sculpt,
    motion,
    width,
    glide,
    phaseReset,
    beatLock,
    punchAmt,
    punchMs,
    // Cohesive dual oscillators + optional FM / Reese intermodulation / analog drift.
    aDetune,
    bDetune,
    aRatio,
    bRatio,
    aPhase,
    bPhase,
    aPm,
    bPm,
    aModel,
    bModel,
    aShape,
    bShape,
    oscBalance,
    stack,
    spread,
    fbTime,
    fbAmount,
    reeseCross,
    crossFm,
    drift,
    // Physical & acoustic vocal tract (Kelly-Lochbaum Tube, All-Pole Formant Cascade, Z-Plane Cavity).
    tractMode,
    vowelA,
    vowelB,
    tractShift,
    tractQ,
    tractPos,
    unvoiced,
    // Warm analog color / saturation.
    foldType,
    drive,
    asym,
    weight,
    // Creamy analog filter + companion Filter 2.
    filterType,
    filterRes,
    filterDrive,
    filterKeytrack,
    filterPos,
    filterRouting,
    filter2Type,
    filter2Cutoff,
    filter2Res,
    filterMix,
    // Dedicated Filter / Tract ADSR (Env 2).
    fEnvAttack,
    fEnvDecay,
    fEnvSustain,
    fEnvRelease,
    fEnvCutoff,
    fEnvTract,
    fEnvVel,
    // Stereo Dimension chorus, Sculpt harmonic bands & Air high-shelf.
    chorus,
    chorusRate,
    sculptDepth,
    sculptCount,
    sculptSpread,
    sculptRes,
    sculptMode,
    air,
    // Cohesive Sub Oscillator, Mono Crossover & Output.
    midGain,
    sideGain,
    xover,
    subSplit,
    fit,
    subWarmth,
    subLevel,
    subOctave,
    subFuse,
    growlLevel,
    squash,
    // Dedicated Amp ADSR (Env 1).
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    ampVelocity,
    limit,
    ceiling,
    quality,
    // Six Motion modulators (LFO / MSEG / Envelope / Drift).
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
    // Voicing & expressive portamento.
    playMode,
    glideMode,
    bendRange,
    octave,
    glideCurve,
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
enum class Unit : std::uint8_t { none, percent, ms, cents, degrees, dB, hz, ratio, harmonic, semitones, speed };

using hba::core::ModScale;

struct ParamSpec {
    std::string_view key;
    std::string_view name;
    ParamKind kind = ParamKind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    Unit unit = Unit::none;
    // real = min + (max - min) * normalised^skew. Zero means logarithmic.
    float skew = 1.0f;
    std::span<const std::string_view> choices = {};
    bool automatable = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    float mutate = 0.0f;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 5> fbTime{"1/4 cyc", "1/2 cyc", "1 cyc", "2 cyc", "4 cyc"};
inline constexpr std::array<std::string_view, 9> beatLock{"8 bars", "4 bars", "2 bars", "1 bar", "1/2",
                                                          "1/4",    "1/8",    "1/16",   "1/32"};
inline constexpr std::array<std::string_view, 3> tractMode{"Tube", "Formant", "Cavity"};
inline constexpr std::array<std::string_view, 6> vowel{"a", "\xc3\xa6", "e", "i", "o", "u"};
inline constexpr std::array<std::string_view, 2> tractPos{"Pre", "Post"};
inline constexpr std::array<std::string_view, 2> subOctave{"Unison", "-1 oct"};
inline constexpr std::array<std::string_view, 8> voiceModel{"Saw",   "Glottal", "Tri",     "Pulse",
                                                            "Hyper", "Sine",    "Soft PD", "Formant"};
inline constexpr std::array<std::string_view, 7> stack{"1", "2", "3", "4", "5", "6", "7"};
inline constexpr std::array<std::string_view, 16> filterType{
    "Clean", "Ladder", "Sallen-Key", "Low-pass", "Notch", "Post-P1",   "LP 24", "HP 12",
    "BP 12", "BP 24",  "Peak",       "Allpass",  "Vowel", "Stagger 5", "Comb+", "Comb-"};
inline constexpr std::array<std::string_view, 4> filterRouting{"Serial", "Parallel", "Inter-Fold", "Split"};
inline constexpr std::array<std::string_view, 16> filter2Type{
    "Off",     "LP 12",     "LP 24",      "HP 12", "BP 12",     "BP 24", "Notch", "Peak",
    "Allpass", "Ladder 24", "Sallen-Key", "Vowel", "Stagger 5", "Comb+", "Comb-", "FreqShift"};
inline constexpr std::array<std::string_view, 11> foldType{"Fold",         "Sine",      "Tube",       "West Fold",
                                                           "Clip",         "Parabolic", "Asym 7:1",   "Asym 4:1",
                                                           "Digital Wrap", "Rectifier", "Soft Bounce"};
inline constexpr std::array<std::string_view, 6> sculptCount{"1", "2", "3", "4", "5", "6"};
inline constexpr std::array<std::string_view, 4> sculptMode{"Bell", "Phaser", "Comb", "Disperse"};
inline constexpr std::array<std::string_view, 3> quality{"2×", "4×", "8×"};
inline constexpr std::array<std::string_view, 2> playMode{"Mono", "Legato"};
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
inline constexpr std::array<std::string_view, 4> octave{"-2 oct", "-1 oct", "0 oct", "+1 oct"};
inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{"Sine",  "Triangle", "Ramp up", "Ramp down", "Square",
                                                          "Steps", "Custom",   "Drift",   "ADSR"};
inline constexpr std::array<std::string_view, 7> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<double, 5> kFbCycles{0.25, 0.5, 1.0, 2.0, 4.0};
inline constexpr std::array<double, 9> kBeatLockQuarters{32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125};
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;
inline constexpr std::array<int, 3> kQualityFactors{2, 4, 8};
inline constexpr std::array<int, 5> kBendSemitones{2, 7, 12, 24, 48};
inline constexpr std::array<int, 4> kOctaveSemitones{-24, -12, 0, 12};
using hba::dsp::kLaneRatios;

enum class TractPos : std::uint8_t { pre, post };
using TractMode = VocalTractMode;
enum class SubOctave : std::uint8_t { unison, downOct };
enum class SculptMode : std::uint8_t { bell, phaser, comb, disperse };
enum class FoldType : std::uint8_t {
    fold,
    sine,
    tube,
    buchla,
    clip,
    parabolic,
    asymSoft,
    asymTube,
    wrap,
    rectifier,
    bounce
};
enum class VoiceModel : std::uint8_t { saw, glottal, tri, pulse, hyper, sine, pd, formant };
enum class FilterType : std::uint8_t {
    clean,
    ladder,
    ms20,
    lowpass,
    notch,
    postPole1,
    lp24,
    hp12,
    bp12,
    bp24,
    peak,
    allpass,
    vowel,
    stagger5,
    combPos,
    combNeg
};
enum class FilterRouting : std::uint8_t { serial, parallel, interFold, split };
enum class Filter2Type : std::uint8_t {
    off,
    lp12,
    lp24,
    hp12,
    bp12,
    bp24,
    notch,
    peak,
    allpass,
    ladder24,
    ms20,
    vowel,
    stagger5,
    combPos,
    combNeg,
    freqShift
};
enum class PlayMode : std::uint8_t { mono, legato };
enum class GlideMode : std::uint8_t { always, legato };
enum class ModShape : std::uint8_t { sine, triangle, rampUp, rampDown, square, steps, custom, drift, adsr };
using ModMode = hba::dsp::LaneMode;

namespace detail {
constexpr ParamSpec amount(std::string_view key, std::string_view name, float def, bool automatable = true) {
    return {.key = key, .name = name, .def = def, .unit = Unit::percent, .automatable = automatable};
}
constexpr ParamSpec bipolar(std::string_view key, std::string_view name, float def, bool automatable = true) {
    return {.key = key, .name = name, .min = -1.0f, .def = def, .unit = Unit::percent, .automatable = automatable};
}
constexpr ParamSpec toggle(std::string_view key, std::string_view name, bool def, bool automatable = true) {
    return {.key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = choices::offOn,
            .automatable = automatable};
}
constexpr ParamSpec choice(std::string_view key, std::string_view name, std::span<const std::string_view> list, int def,
                           bool automatable = true) {
    return {.key = key,
            .name = name,
            .kind = ParamKind::choice,
            .max = static_cast<float>(list.size() - 1),
            .def = static_cast<float>(def),
            .choices = list,
            .automatable = automatable};
}
constexpr ParamSpec ranged(std::string_view key, std::string_view name, float min, float max, float def, Unit unit,
                           float skew = 1.0f, bool automatable = true) {
    return {.key = key,
            .name = name,
            .min = min,
            .max = max,
            .def = def,
            .unit = unit,
            .skew = skew,
            .automatable = automatable};
}
constexpr ParamSpec moved(ParamSpec spec, ModScale scale, float reach = 0.0f) {
    spec.mod = scale;
    spec.modReach = reach;
    return spec;
}
constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}
} // namespace detail

namespace detail {
inline constexpr hba::core::LaneDesign kLaneDesign{.words = {"", "rate", "phase", "depth", "shape", "follow", "ratio",
                                                             "mode", "Hz", "sustain", "loop", "feel", "speed", "swing"},
                                                   .hzFloor = hba::dsp::kLaneFloorHz,
                                                   .depthMin = -1.0f};
inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>(kLaneDesign);
inline constexpr std::array<hba::core::LaneField, 14> kLaneOrder{
    hba::core::LaneField::on,      hba::core::LaneField::rate,  hba::core::LaneField::phase,
    hba::core::LaneField::depth,   hba::core::LaneField::shape, hba::core::LaneField::follow,
    hba::core::LaneField::ratio,   hba::core::LaneField::mode,  hba::core::LaneField::hz,
    hba::core::LaneField::sustain, hba::core::LaneField::loop,  hba::core::LaneField::feel,
    hba::core::LaneField::speed,   hba::core::LaneField::swing};

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    const auto choice = static_cast<int>(row.def);
    switch (row.field) {
    case F::on:
    case F::loop:
        return toggle(row.key, row.name, row.def != 0.0f, false);
    case F::rate:
        return detail::choice(row.key, row.name, choices::modRate, choice, false);
    case F::shape:
        return detail::choice(row.key, row.name, choices::modShape, choice, false);
    case F::follow:
        return detail::choice(row.key, row.name, choices::modFollow, choice, false);
    case F::ratio:
        return detail::choice(row.key, row.name, choices::modRatio, choice, false);
    case F::mode:
        return detail::choice(row.key, row.name, choices::modMode, choice, false);
    case F::feel:
        return detail::choice(row.key, row.name, choices::modFeel, choice, false);
    case F::phase:
        return ranged(row.key, row.name, row.min, row.max, row.def, Unit::degrees, 1.0f, false);
    case F::depth:
        return bipolar(row.key, row.name, row.def);
    case F::hz:
        return moved(ranged(row.key, row.name, row.min, row.max, row.def, Unit::hz, 0.0f, false), ModScale::none);
    case F::sustain:
        return amount(row.key, row.name, row.def, false);
    case F::speed:
        return moved(ranged(row.key, row.name, row.min, row.max, row.def, Unit::speed, 0.0f, false), ModScale::octaves,
                     2.0f);
    case F::swing:
        return ranged(row.key, row.name, row.min, row.max, row.def, Unit::percent, 1.0f, false);
    }
    return {};
}

constexpr auto lane(int m, const hba::core::LaneDefaults& defaults) {
    return hba::core::writeLane<ParamSpec>(
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, kLaneOrder, defaults, kLaneDesign), laneSpec);
}
} // namespace detail

#define TF_MACRO(n) detail::moved(detail::amount("macro" #n, "Macro " #n, 0.0f), ModScale::none)

// Default Init patch ("Velvet Roller"): cohesive Saw + Glottal + phase-locked Sub fused through the
// physical Kelly-Lochbaum vocal tube, creamy 24 dB Ladder LP with snappy Filter/Tract ADSR (Env 2),
// warm Tube touch, and silky Stereo Dimension above 110 Hz — zero forced FM or harshness.
namespace detail {
inline constexpr ParamSpec kFixedRows[]{
    TF_MACRO(1),
    TF_MACRO(2),
    TF_MACRO(3),
    TF_MACRO(4),
    TF_MACRO(5),
    TF_MACRO(6),
    TF_MACRO(7),
    TF_MACRO(8),
    detail::mutates(0.25f, detail::amount("morphX", "Morph X", 0.32f)),
    detail::mutates(0.25f, detail::amount("morphY", "Morph Y", 0.48f)),
    detail::mutates(0.15f, detail::amount("coupling", "Coupling", 0.0f)),
    detail::amount("beat", "Beat", 0.45f),
    detail::mutates(0.2f, detail::moved(detail::ranged("cutoff", "Cutoff", 28.0f, 18000.0f, 680.0f, Unit::hz, 0.0f),
                                        ModScale::octaves, 4.0f)),
    detail::mutates(0.2f, detail::amount("tract", "Tract", 0.42f)),
    detail::mutates(0.2f, detail::amount("warp", "Warp", 0.14f)),
    detail::mutates(0.15f, detail::ranged("sculpt", "Sculpt", 1.5f, 48.0f, 6.0f, Unit::harmonic, 0.0f)),
    detail::mutates(0.15f, detail::amount("motion", "Motion", 0.70f)),
    detail::mutates(0.15f, detail::amount("width", "Width", 0.55f)),
    detail::ranged("glide", "Glide", 0.0f, 500.0f, 28.0f, Unit::ms, 3.0f),
    detail::toggle("phaseReset", "Phase reset", false, false),
    detail::toggle("beatLock", "Beat lock", false, false),
    detail::mutates(0.15f, detail::ranged("punchAmt", "Punch", 0.0f, 24.0f, 0.0f, Unit::semitones)),
    detail::mutates(0.15f,
                    detail::moved(detail::ranged("punchMs", "Punch time", 5.0f, 180.0f, 30.0f, Unit::ms, 2.0f, false),
                                  ModScale::octaves)),
    detail::ranged("aDetune", "A detune", -50.0f, 50.0f, 6.0f, Unit::cents),
    detail::ranged("bDetune", "B detune", -50.0f, 50.0f, -6.0f, Unit::cents),
    detail::moved(detail::ranged("aRatio", "A ratio", 0.25f, 8.0f, 1.0f, Unit::ratio, 0.0f, false), ModScale::octaves,
                  1.0f),
    detail::moved(detail::ranged("bRatio", "B ratio", 0.25f, 8.0f, 1.0f, Unit::ratio, 0.0f, false), ModScale::octaves,
                  1.0f),
    detail::moved(detail::ranged("aPhase", "A phase", 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f, false), ModScale::wrap,
                  90.0f),
    detail::moved(detail::ranged("bPhase", "B phase", 0.0f, 360.0f, 90.0f, Unit::degrees, 1.0f, false), ModScale::wrap,
                  90.0f),
    detail::mutates(0.15f, detail::bipolar("aPm", "A PM", 0.0f, false)),
    detail::mutates(0.15f, detail::bipolar("bPm", "B PM", 0.0f, false)),
    detail::choice("aModel", "A model", choices::voiceModel, static_cast<int>(VoiceModel::saw), false),
    detail::choice("bModel", "B model", choices::voiceModel, static_cast<int>(VoiceModel::glottal), false),
    detail::mutates(0.25f, detail::amount("aShape", "A shape", 0.15f)),
    detail::mutates(0.25f, detail::amount("bShape", "B shape", 0.45f)),
    detail::mutates(0.2f, detail::amount("oscBalance", "Osc mix", 0.48f)),
    detail::choice("stack", "Stack", choices::stack, 0, false),
    detail::mutates(0.2f, detail::amount("spread", "Spread", 0.30f, false)),
    detail::choice("fbTime", "Feedback time", choices::fbTime, 2, false),
    detail::mutates(0.1f, detail::amount("fbAmount", "Feedback", 0.0f, false)),
    detail::mutates(0.2f, detail::amount("reeseCross", "Reese cross", 0.40f)),
    detail::mutates(0.1f, detail::bipolar("crossFm", "Cross FM", 0.0f)),
    detail::mutates(0.15f, detail::amount("drift", "Drift", 0.18f, false)),
    detail::choice("tractMode", "Tract mode", choices::tractMode, static_cast<int>(VocalTractMode::tube), false),
    detail::choice("vowelA", "Vowel A", choices::vowel, 5, false),
    detail::choice("vowelB", "Vowel B", choices::vowel, 2, false),
    detail::mutates(0.15f, detail::moved(detail::ranged("tractShift", "Size", -12.0f, 12.0f, -2.0f, Unit::semitones),
                                         ModScale::linear, 12.0f)),
    detail::mutates(0.2f, detail::amount("tractQ", "Focus", 0.45f)),
    detail::choice("tractPos", "Tract pos", choices::tractPos, static_cast<int>(TractPos::pre), false),
    detail::mutates(0.1f, detail::amount("unvoiced", "Breath", 0.0f)),
    detail::choice("foldType", "Color type", choices::foldType, static_cast<int>(FoldType::tube), false),
    detail::mutates(0.2f, detail::amount("drive", "Drive", 0.18f)),
    detail::mutates(0.15f, detail::amount("asym", "Asym", 0.12f)),
    detail::mutates(0.15f, detail::amount("weight", "Weight", 0.10f)),
    detail::choice("filterType", "Filter", choices::filterType, static_cast<int>(FilterType::ladder), false),
    detail::mutates(0.2f, detail::amount("filterRes", "Resonance", 0.24f)),
    detail::mutates(0.15f, detail::amount("filterDrive", "Filter drive", 0.18f)),
    detail::amount("filterKeytrack", "Keytrack", 0.40f),
    detail::choice("filterPos", "Filter pos", choices::tractPos, static_cast<int>(TractPos::post), false),
    detail::choice("filterRouting", "Filter routing", choices::filterRouting, 0, false),
    detail::choice("filter2Type", "Filter 2", choices::filter2Type, static_cast<int>(Filter2Type::off), false),
    detail::mutates(0.2f, detail::moved(detail::ranged("filter2Cutoff", "Filter 2 cutoff", 28.0f, 18000.0f, 2400.0f,
                                                       Unit::hz, 0.0f),
                                        ModScale::octaves, 4.0f)),
    detail::mutates(0.2f, detail::amount("filter2Res", "Filter 2 res", 0.25f)),
    detail::mutates(0.15f, detail::amount("filterMix", "Filter mix", 0.50f)),
    detail::mutates(
        0.15f, detail::moved(detail::ranged("fEnvAttack", "Env 2 attack", 1.0f, 2000.0f, 4.0f, Unit::ms, 2.5f, false),
                             ModScale::octaves)),
    detail::mutates(0.2f,
                    detail::moved(detail::ranged("fEnvDecay", "Env 2 decay", 10.0f, 4000.0f, 360.0f, Unit::ms, 2.5f),
                                  ModScale::octaves)),
    detail::mutates(0.2f, detail::amount("fEnvSustain", "Env 2 sustain", 0.28f)),
    detail::mutates(0.15f, detail::moved(detail::ranged("fEnvRelease", "Env 2 release", 5.0f, 4000.0f, 260.0f, Unit::ms,
                                                        2.5f, false),
                                         ModScale::octaves)),
    detail::mutates(0.2f, detail::bipolar("fEnvCutoff", "Env → Cutoff", 0.42f)),
    detail::mutates(0.2f, detail::bipolar("fEnvTract", "Env → Tract", 0.22f)),
    detail::amount("fEnvVel", "Env 2 velocity", 0.55f, false),
    detail::mutates(0.2f, detail::amount("chorus", "Dimension", 0.24f)),
    detail::ranged("chorusRate", "Dimension rate", 0.1f, 4.0f, 0.42f, Unit::hz, 0.0f, false),
    detail::mutates(0.15f, detail::bipolar("sculptDepth", "Sculpt depth", 0.0f)),
    detail::choice("sculptCount", "Sculpt bands", choices::sculptCount, 2, false),
    detail::mutates(0.15f, detail::moved(detail::ranged("sculptSpread", "Sculpt spread", 1.2f, 4.0f, 2.0f, Unit::ratio,
                                                        0.0f, false),
                                         ModScale::octaves, 1.0f)),
    detail::mutates(0.15f, detail::amount("sculptRes", "Sculpt resonance", 0.35f)),
    detail::choice("sculptMode", "Sculpt mode", choices::sculptMode, 0, false),
    detail::mutates(0.15f, detail::amount("air", "Air", 0.0f)),
    detail::ranged("midGain", "Mid", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f, false),
    detail::ranged("sideGain", "Side", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f, false),
    detail::moved(detail::ranged("xover", "Mono below", 60.0f, 250.0f, 110.0f, Unit::hz, 0.0f), ModScale::octaves,
                  1.0f),
    detail::moved(detail::ranged("subSplit", "Sub split", 1.5f, 6.0f, 2.5f, Unit::harmonic, 0.0f, false),
                  ModScale::octaves, 1.0f),
    detail::ranged("fit", "Fit", 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f, false),
    detail::mutates(0.2f, detail::amount("subWarmth", "Sub warmth", 0.25f)),
    detail::amount("subLevel", "Sub", 0.38f),
    detail::choice("subOctave", "Sub octave", choices::subOctave, static_cast<int>(SubOctave::unison), false),
    detail::amount("subFuse", "Sub bypass", 0.0f),
    detail::amount("growlLevel", "Body", 0.90f, false),
    detail::mutates(0.1f, detail::amount("squash", "Squash", 0.0f)),
    detail::mutates(0.15f,
                    detail::moved(detail::ranged("ampAttack", "Attack", 1.0f, 2000.0f, 3.0f, Unit::ms, 2.5f, false),
                                  ModScale::octaves)),
    detail::mutates(0.2f, detail::moved(detail::ranged("ampDecay", "Decay", 10.0f, 4000.0f, 480.0f, Unit::ms, 2.5f),
                                        ModScale::octaves)),
    detail::mutates(0.15f, detail::amount("ampSustain", "Sustain", 0.78f)),
    detail::mutates(0.2f, detail::moved(detail::ranged("ampRelease", "Release", 5.0f, 4000.0f, 180.0f, Unit::ms, 2.5f),
                                        ModScale::octaves)),
    detail::amount("ampVelocity", "Velocity", 0.45f, false),
    detail::toggle("limit", "Limit", true, false),
    detail::ranged("ceiling", "Ceiling", -12.0f, 0.0f, -0.5f, Unit::dB),
    detail::choice("quality", "Quality", choices::quality, 1, false),
};
} // namespace detail

inline constexpr std::array<ParamSpec, kParamCount> kParams = hba::core::joinRows(
    std::to_array(detail::kFixedRows),
    // Mod 1 breathes gently over 2 bars; Mods 2..6 ready on tap without turning Init into an LFO storm.
    detail::lane(0, {.on = 1.0f,
                     .rate = 4,
                     .depth = 0.30f,
                     .shape = static_cast<float>(ModShape::sine),
                     .mode = static_cast<float>(ModMode::sync)}),
    detail::lane(1, {.rate = 6,
                     .phase = 90.0f,
                     .depth = 0.35f,
                     .shape = static_cast<float>(ModShape::triangle),
                     .mode = static_cast<float>(ModMode::sync)}),
    detail::lane(2, {.rate = 7,
                     .phase = 180.0f,
                     .depth = 0.30f,
                     .shape = static_cast<float>(ModShape::sine),
                     .mode = static_cast<float>(ModMode::sync)}),
    detail::lane(3, {.rate = 8,
                     .phase = 270.0f,
                     .depth = 0.25f,
                     .shape = static_cast<float>(ModShape::sine),
                     .mode = static_cast<float>(ModMode::sync)}),
    detail::lane(4, {.rate = 6,
                     .shape = static_cast<float>(ModShape::adsr),
                     .mode = static_cast<float>(ModMode::oneShot),
                     .sustain = 0.5f}),
    detail::lane(5, {.on = 1.0f,
                     .rate = 3,
                     .depth = 0.22f,
                     .shape = static_cast<float>(ModShape::drift),
                     .mode = static_cast<float>(ModMode::sync)}),
    std::to_array<ParamSpec>({
        detail::choice("playMode", "Play mode", choices::playMode, static_cast<int>(PlayMode::legato), false),
        detail::choice("glideMode", "Portamento", choices::glideMode, static_cast<int>(GlideMode::legato), false),
        detail::choice("bendRange", "Bend range", choices::bendRange, 2, false),
        detail::choice("octave", "Octave", choices::octave, 2, false),
        detail::bipolar("glideCurve", "Glide curve", 0.20f, false),
    }));

#undef TF_MACRO

constexpr const ParamSpec& spec(ParamId id) { return kParams[static_cast<std::size_t>(id)]; }

namespace detail {
constexpr int automatableCount() {
    int automatable = 0;
    for (const auto& p : kParams)
        automatable += p.automatable ? 1 : 0;
    return automatable;
}
constexpr bool tableIsValid() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& p = kParams[i];
        if (p.key.empty() || p.name.empty())
            return false;
        if (!(p.min < p.max))
            return false;
        if (p.def < p.min || p.def > p.max)
            return false;
        if (p.skew < 0.0f)
            return false;
        if (p.skew == 0.0f && p.min <= 0.0f)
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

static_assert(detail::tableIsValid(), "parameter table is inconsistent");
static_assert(detail::automatableCount() <= 64, "Live shows an empty device panel above 64 automatable parameters");
static_assert(static_cast<int>(ParamId::macro8) == 7 && spec(ParamId::macro8).key == "macro8",
              "the eight macros are the first eight parameters");
static_assert(spec(ParamId::morphX).key == "morphX" && spec(ParamId::morphY).key == "morphY", "Hero X/Y layout");
static_assert(spec(ParamId::cutoff).key == "cutoff" && spec(ParamId::filterKeytrack).key == "filterKeytrack",
              "kParams order");
static_assert(spec(ParamId::fEnvAttack).key == "fEnvAttack" && spec(ParamId::fEnvVel).key == "fEnvVel", "Env 2 layout");
static_assert(spec(ParamId::chorus).key == "chorus" && spec(ParamId::chorusRate).key == "chorusRate",
              "Dimension layout");
static_assert(spec(ParamId::subOctave).key == "subOctave" && spec(ParamId::subFuse).key == "subFuse", "Sub layout");
static_assert(spec(ParamId::mod6Swing).key == "mod6Swing" && spec(modParam(2, ModField::depth)).key == "mod3Depth",
              "modulator layout");
static_assert(spec(ParamId::glideCurve).key == "glideCurve" && spec(ParamId::playMode).key == "playMode",
              "voicing layout");
static_assert(kFbCycles.size() == choices::fbTime.size());
static_assert(kBeatLockQuarters.size() == choices::beatLock.size());
static_assert(kModRateQuarters.size() == choices::modRate.size());
static_assert(choices::modFeel.size() == hba::dsp::kLaneFeelFactors.size());
static_assert(kLaneRatios.size() == choices::modRatio.size());
static_assert(choices::modFollow.size() == static_cast<std::size_t>(kModCount) + 1);
static_assert(choices::modShape.size() == static_cast<std::size_t>(ModShape::adsr) + 1);
static_assert(static_cast<int>(ModShape::adsr) == static_cast<int>(hba::dsp::LaneWaveform::adsr));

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
float clampValue(const ParamSpec& spec, float real);
std::string formatValue(const ParamSpec& spec, float real);
std::optional<float> parseValueText(const ParamSpec& spec, std::string_view text);

} // namespace tf
