// The parameter table. The engine's Params, the plugin's host parameters, the interface's labels and the
// modulation destinations all derive from it, so a parameter is defined exactly once.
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

namespace tf {

enum class ParamId : std::uint8_t {
    // The eight assignable macros come first: hosts and controllers (Push, Live's device bank) map a
    // plugin's first eight parameters to their first bank.
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,
    coupling,
    beat,
    reach,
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
    stack,
    spread,
    fbTime,
    fbAmount,
    vowelA,
    vowelB,
    morph,
    tractShift,
    tractQ,
    tractPos,
    foldType,
    drive,
    asym,
    weight,
    filterType,
    filterRes,
    filterDrive,
    filterPos,
    sculptDepth,
    sculptCount,
    sculptSpread,
    sculptRes,
    sculptMode,
    midGain,
    sideGain,
    xover,
    subSplit,
    fit,
    subWarmth,
    subLevel,
    growlLevel,
    squash,
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    ampVelocity,
    limit,
    ceiling,
    quality,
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
    playMode,
    glideMode,
    bendRange,
    octave,
    reeseCross,
    crossFm,
    unvoiced,
    tractMode,
    filterRouting,
    filter2Type,
    filter2Cutoff,
    filter2Res,
    filterMix,
    air,
    glideCurve,
    count
};

inline constexpr int kParamCount = static_cast<int>(ParamId::count);
inline constexpr int kMacroCount = 8;
// The modulators: each an LFO, a drawn curve (MSEG) or an envelope, routed to anything by the matrix.
inline constexpr int kModCount = 6;

// A modulator's parameters, in the table's order. Feel stretches its cycle (straight, dotted, triplet), speed
// reads it faster or slower in musical steps and swing delays every second sixteenth (hba/dsp/lane_math.h,
// "Musical time").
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

// Unit decides how a value is shown. `percent` shows a 0..1 (or -1..1) value
// multiplied by 100; `speed` shows the musical step a modulator plays at ("×2", "÷1.5"), which is the
// value the engine uses (hba::dsp::laneSpeedStep).
enum class Unit : std::uint8_t { none, percent, ms, cents, degrees, dB, hz, ratio, harmonic, semitones, speed };

// How a modulation route moves a parameter: the studio's scales (hba/core/modulation.h).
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
    // How far a route at amount 1 moves it, in octaves or in its own units. Zero: two octaves on a
    // logarithmic scale, otherwise half the range.
    float modReach = 0.0f;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn { "Off", "On" };
// Feedback delay in cycles of the note: the loop is a comb on its harmonics.
inline constexpr std::array<std::string_view, 5> fbTime { "1/4 cyc", "1/2 cyc", "1 cyc", "2 cyc", "4 cyc" };
// What the Beat macro selects while Beat lock is on: one roll per this length.
inline constexpr std::array<std::string_view, 9> beatLock {
    "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32"
};
inline constexpr std::array<std::string_view, 6> vowel { "a", "æ", "e", "i", "o", "u" };
inline constexpr std::array<std::string_view, 8> tractMode{"Vowel",    "Oiyai",  "MyaOh", "Yeeah",
                                                           "FreeForm", "UooLha", "Boom",  "Blaster"};
inline constexpr std::array<std::string_view, 2> tractPos{"Pre", "Post"};
// What each reese voice plays: Sine, Saw, Pulse, PD, seven-saw Hyper, or formant-shaping FM
// (All harmonics, Odd harmonics, or dual Resonant formant carrier).
inline constexpr std::array<std::string_view, 8> voiceModel{"Sine",  "Saw",    "Pulse",  "PD",
                                                            "Hyper", "FS All", "FS Odd", "FS Res"};
inline constexpr std::array<std::string_view, 7> stack{"1", "2", "3", "4", "5", "6", "7"};
// Clean is a plain 24 dB/oct Butterworth, which ignores Resonance and Drive. Models 6..15 come from the
// studio's shared filter catalogue (hba::dsp::Filter).
inline constexpr std::array<std::string_view, 16> filterType{
    "Clean", "Ladder", "Sallen-Key", "Low-pass", "Notch",   "Post-P1",  "LP 24", "HP 12",
    "BP 12", "BP 24",  "Peak",       "Allpass",  "Vowel",   "Stagger 5", "Comb+", "Comb-"};
inline constexpr std::array<std::string_view, 4> filterRouting{"Serial", "Parallel", "Inter-Fold", "Split"};
inline constexpr std::array<std::string_view, 16> filter2Type{
    "Off",   "LP 12",   "LP 24",      "HP 12",   "BP 12",     "BP 24", "Notch", "Peak",
    "Allpass", "Ladder 24", "Sallen-Key", "Vowel", "Stagger 5", "Comb+", "Comb-", "FreqShift"};
inline constexpr std::array<std::string_view, 11> foldType{
    "Fold",     "Sine",     "Tube",         "West Fold", "Clip",        "Parabolic",
    "Asym 7:1", "Asym 4:1", "Digital Wrap", "Rectifier", "Soft Bounce",
};
inline constexpr std::array<std::string_view, 6> sculptCount { "1", "2", "3", "4", "5", "6" };
inline constexpr std::array<std::string_view, 4> sculptMode{"Bell", "Phaser", "Comb", "Disperse"};
inline constexpr std::array<std::string_view, 3> quality { "2×", "4×", "8×" };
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
// A modulator's cycle in straight note values, from 32 bars down to a 32nd note; its feel makes it dotted
// or a triplet.
inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
// "Custom" plays the modulator's drawn curve; "Drift" is a smooth random walk to a new level every cycle;
// "ADSR" rises, falls to a plateau and releases, for the Envelope mode.
inline constexpr std::array<std::string_view, 9> modShape{"Sine",  "Triangle", "Ramp up", "Ramp down", "Square",
                                                          "Steps", "Custom",   "Drift",   "ADSR"};
// A modulator plays its own shape, or follows another's shape at a ratio of its rate.
inline constexpr std::array<std::string_view, 7> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
// Envelope plays one cycle from the note (the shared 1-Shot), held at Sustain and released after it.
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
}

// Feedback delay per choice, in cycles of the note.
inline constexpr std::array<double, 5> kFbCycles { 0.25, 0.5, 1.0, 2.0, 4.0 };
// Quarter notes per roll for each Beat lock division.
inline constexpr std::array<double, 9> kBeatLockQuarters { 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
// Quarter notes per cycle for each modulator rate, straight (the feel stretches it).
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;
inline constexpr std::array<int, 3> kQualityFactors { 2, 4, 8 };
inline constexpr std::array<int, 5> kBendSemitones{2, 7, 12, 24, 48};
inline constexpr std::array<int, 4> kOctaveSemitones{-24, -12, 0, 12};
// How many times faster than its leader a following modulator runs.
using hba::dsp::kLaneRatios;

enum class TractPos : std::uint8_t { pre, post };
enum class TractMode : std::uint8_t { vowel, oiyai, myaOh, yeeah, freeForm, uooLha, boom, blaster };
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
enum class VoiceModel : std::uint8_t { sine, saw, pulse, pd, hyper, fsAll, fsOdd, fsRes };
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
// Sync, Retrig, Envelope (the shared 1-Shot), Free, Free R.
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
    return { .key = key, .name = name, .kind = ParamKind::choice, .max = static_cast<float>(list.size() - 1),
             .def = static_cast<float>(def), .choices = list, .automatable = automatable };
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
// A parameter with its own modulation scale or reach.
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

// Only a modulator's depth is automatable: the rest shapes it rather than performs it, and Live shows an
// empty device panel above 64 automatable parameters. Speed is a destination on the octaves scale reaching two
// octaves (a full-depth route sweeps ÷4..×4) and plays the nearest musical step; swing moves linearly.
#define TF_MOD(n, rate, phase, depth, shape, mode, sustain)                                                            \
    detail::toggle("mod" #n "On", "Mod " #n, true, false),                                                             \
        detail::choice("mod" #n "Rate", "Mod " #n " rate", choices::modRate, rate, false),                             \
        detail::ranged("mod" #n "Phase", "Mod " #n " phase", 0.0f, 360.0f, phase, Unit::degrees, 1.0f, false),         \
        detail::bipolar("mod" #n "Depth", "Mod " #n " depth", depth),                                                  \
        detail::choice("mod" #n "Shape", "Mod " #n " shape", choices::modShape, static_cast<int>(shape), false),       \
        detail::choice("mod" #n "Follow", "Mod " #n " follow", choices::modFollow, 0, false),                          \
        detail::choice("mod" #n "Ratio", "Mod " #n " ratio", choices::modRatio, 3, false),                             \
        detail::choice("mod" #n "Mode", "Mod " #n " mode", choices::modMode, static_cast<int>(mode), false),           \
        detail::moved(detail::ranged("mod" #n "Hz", "Mod " #n " Hz", hba::dsp::kLaneFloorHz, hba::dsp::kLaneMaxHz,     \
                                     hba::dsp::kLaneDefaultHz, Unit::hz, 0.0f, false),                                 \
                      ModScale::none),                                                                                 \
        detail::amount("mod" #n "Sustain", "Mod " #n " sustain", sustain, false),                                      \
        detail::toggle("mod" #n "Loop", "Mod " #n " loop", false, false),                                              \
        detail::choice("mod" #n "Feel", "Mod " #n " feel", choices::modFeel, 0, false),                                \
        detail::moved(detail::ranged("mod" #n "Speed", "Mod " #n " speed", hba::dsp::kLaneSpeedMin,                    \
                                     hba::dsp::kLaneSpeedMax, 1.0f, Unit::speed, 0.0f, false),                         \
                      ModScale::octaves, 2.0f),                                                                        \
        detail::ranged("mod" #n "Swing", "Mod " #n " swing", hba::dsp::kLaneSwingMin, hba::dsp::kLaneSwingMax,         \
                       hba::dsp::kLaneSwingMin, Unit::percent, 1.0f, false)

#define TF_MACRO(n) detail::moved(detail::amount("macro" #n, "Macro " #n, 0.0f), ModScale::none)

// Mutate (detail::mutates) varies the growl: the coupled pair's shape and PM, the tract, the folds, the filter and
// sculpt, and the envelope. It leaves alone the macros, Beat, the pair's tuning (ratios, detune, phases) and models,
// the stack, the sub's crossover, split, fit and level, the layers' levels, the modulators, the voicing and the output.
// Reach and Drive sit where a velocity-0 note sits: the default patch's
// velocity routes add 0.525 octave and 0.0875 at full velocity (Coupled Reese's 96 and 0.42).
inline constexpr std::array<ParamSpec, kParamCount> kParams{{
    TF_MACRO(1),
    TF_MACRO(2),
    TF_MACRO(3),
    TF_MACRO(4),
    TF_MACRO(5),
    TF_MACRO(6),
    TF_MACRO(7),
    TF_MACRO(8),
    detail::mutates(0.2f, detail::amount("coupling", "Coupling", 0.72f)),
    detail::amount("beat", "Beat", 0.38f),
    detail::mutates(0.15f, detail::ranged("reach", "Reach", 2.0f, 256.0f, 66.7161f, Unit::harmonic, 0.0f)),
    detail::mutates(0.2f, detail::amount("tract", "Tract", 0.61f)),
    detail::mutates(0.25f, detail::amount("warp", "Warp", 0.46f)),
    detail::mutates(0.15f, detail::ranged("sculpt", "Sculpt", 1.5f, 48.0f, 6.0f, Unit::harmonic, 0.0f)),
    detail::mutates(0.2f, detail::amount("motion", "Motion", 0.78f)),
    detail::mutates(0.15f, detail::amount("width", "Width", 0.64f)),
    detail::ranged("glide", "Glide", 0.0f, 500.0f, 22.0f, Unit::ms, 3.0f),
    detail::toggle("phaseReset", "Phase reset", true, false),
    detail::toggle("beatLock", "Beat lock", false, false),
    detail::mutates(0.15f, detail::ranged("punchAmt", "Punch", 0.0f, 24.0f, 0.0f, Unit::semitones)),
    detail::mutates(0.2f,
                    detail::moved(detail::ranged("punchMs", "Punch time", 5.0f, 180.0f, 32.0f, Unit::ms, 2.0f, false),
                                  ModScale::octaves)),
    detail::ranged("aDetune", "A detune", -50.0f, 50.0f, 19.0f, Unit::cents),
    detail::ranged("bDetune", "B detune", -50.0f, 50.0f, -19.0f, Unit::cents),
    detail::moved(detail::ranged("aRatio", "A ratio", 0.25f, 8.0f, 1.0f, Unit::ratio, 0.0f), ModScale::octaves, 1.0f),
    detail::moved(detail::ranged("bRatio", "B ratio", 0.25f, 8.0f, 1.0f, Unit::ratio, 0.0f), ModScale::octaves, 1.0f),
    // The voices' phases move 90 degrees at full depth.
    detail::moved(detail::ranged("aPhase", "A phase", 0.0f, 360.0f, 0.0f, Unit::degrees), ModScale::wrap, 90.0f),
    detail::moved(detail::ranged("bPhase", "B phase", 0.0f, 360.0f, 180.0f, Unit::degrees), ModScale::wrap, 90.0f),
    detail::mutates(0.2f, detail::bipolar("aPm", "A PM", 0.62f)),
    detail::mutates(0.2f, detail::bipolar("bPm", "B PM", -0.48f)),
    detail::choice("aModel", "A model", choices::voiceModel, 0, false),
    detail::choice("bModel", "B model", choices::voiceModel, 0, false),
    detail::mutates(0.25f, detail::amount("aShape", "A shape", 0.16f)),
    detail::mutates(0.25f, detail::amount("bShape", "B shape", 0.16f)),
    detail::choice("stack", "Stack", choices::stack, 0, false),
    detail::mutates(0.2f, detail::amount("spread", "Spread", 0.35f, false)),
    detail::mutates(0.15f, detail::choice("fbTime", "Feedback time", choices::fbTime, 2, false)),
    detail::mutates(0.2f, detail::amount("fbAmount", "Feedback", 0.49f)),
    detail::mutates(0.2f, detail::choice("vowelA", "Vowel A", choices::vowel, 1, false)),
    detail::mutates(0.2f, detail::choice("vowelB", "Vowel B", choices::vowel, 5, false)),
    detail::mutates(0.25f, detail::amount("morph", "Morph", 0.63f)),
    detail::mutates(0.15f, detail::moved(detail::ranged("tractShift", "Shift", -24.0f, 24.0f, 0.0f, Unit::semitones),
                                         ModScale::linear, 18.0f)),
    detail::mutates(0.2f, detail::amount("tractQ", "Tract Q", 0.50f)),
    detail::choice("tractPos", "Tract pos", choices::tractPos, 0, false),
    detail::mutates(0.15f, detail::choice("foldType", "Fold type", choices::foldType, 0, false)),
    detail::mutates(0.2f, detail::amount("drive", "Drive", 0.3325f)),
    detail::mutates(0.2f, detail::amount("asym", "Asym", 0.18f)),
    detail::mutates(0.2f, detail::amount("weight", "Weight", 0.22f)),
    detail::choice("filterType", "Filter", choices::filterType, 0, false),
    detail::mutates(0.2f, detail::amount("filterRes", "Resonance", 0.25f)),
    detail::mutates(0.2f, detail::amount("filterDrive", "Filter drive", 0.0f)),
    detail::choice("filterPos", "Filter pos", choices::tractPos, 1, false),
    detail::mutates(0.2f, detail::bipolar("sculptDepth", "Sculpt depth", -0.5f)),
    detail::choice("sculptCount", "Sculpt bands", choices::sculptCount, 2, false),
    detail::mutates(0.2f,
                    detail::moved(detail::ranged("sculptSpread", "Sculpt spread", 1.2f, 4.0f, 2.0f, Unit::ratio, 0.0f),
                                  ModScale::octaves, 1.0f)),
    detail::mutates(0.2f, detail::amount("sculptRes", "Sculpt resonance", 0.5f)),
    detail::choice("sculptMode", "Sculpt mode", choices::sculptMode, 0, false),
    detail::ranged("midGain", "Mid", -12.0f, 12.0f, 0.0f, Unit::dB),
    detail::ranged("sideGain", "Side", -12.0f, 12.0f, 4.2f, Unit::dB),
    detail::moved(detail::ranged("xover", "Crossover", 60.0f, 300.0f, 100.0f, Unit::hz, 0.0f), ModScale::octaves, 1.0f),
    detail::moved(detail::ranged("subSplit", "Sub split", 1.5f, 6.0f, 2.75f, Unit::harmonic, 0.0f), ModScale::octaves,
                  1.0f),
    detail::ranged("fit", "Fit", 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f, false),
    detail::mutates(0.2f, detail::amount("subWarmth", "Sub warmth", 0.26f)),
    detail::amount("subLevel", "Sub", 0.5f),
    detail::amount("growlLevel", "Growl", 1.0f),
    detail::mutates(0.2f, detail::amount("squash", "Squash", 0.3f)),
    detail::mutates(0.15f,
                    detail::moved(detail::ranged("ampAttack", "Attack", 1.0f, 500.0f, 2.0f, Unit::ms, 2.5f, false),
                                  ModScale::octaves)),
    detail::mutates(0.2f,
                    detail::moved(detail::ranged("ampDecay", "Decay", 10.0f, 2000.0f, 180.0f, Unit::ms, 2.5f, false),
                                  ModScale::octaves)),
    detail::mutates(0.15f, detail::amount("ampSustain", "Sustain", 1.0f)),
    detail::mutates(0.2f,
                    detail::moved(detail::ranged("ampRelease", "Release", 5.0f, 2000.0f, 30.0f, Unit::ms, 2.5f, false),
                                  ModScale::octaves)),
    // How far a soft note falls below a full one: level x (1 - this x (1 - velocity)).
    detail::amount("ampVelocity", "Velocity", 0.21f, false),
    detail::toggle("limit", "Limit", true, false),
    detail::ranged("ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, Unit::dB),
    detail::choice("quality", "Quality", choices::quality, 1, false),
    // Rates 1/8, 1/4, 1/8, 1/2 with their phases and depths, then a half-note envelope and a slow
    // two-bar drift ready to be routed.
    TF_MOD(1, 8, 0.0f, 0.62f, ModShape::sine, ModMode::sync, 1.0f),
    TF_MOD(2, 7, 90.0f, 0.79f, ModShape::sine, ModMode::sync, 1.0f),
    TF_MOD(3, 8, 180.0f, 0.46f, ModShape::sine, ModMode::sync, 1.0f),
    TF_MOD(4, 6, 270.0f, 0.38f, ModShape::sine, ModMode::sync, 1.0f),
    TF_MOD(5, 6, 0.0f, 1.0f, ModShape::adsr, ModMode::oneShot, 0.7f),
    TF_MOD(6, 4, 0.0f, 1.0f, ModShape::drift, ModMode::sync, 1.0f),
    detail::choice("playMode", "Play mode", choices::playMode, 1, false),
    detail::choice("glideMode", "Portamento", choices::glideMode, 1, false),
    detail::choice("bendRange", "Bend range", choices::bendRange, 2, false),
    detail::choice("octave", "Octave", choices::octave, 2, false),
    detail::mutates(0.2f, detail::amount("reeseCross", "Reese cross", 0.0f)),
    detail::mutates(0.2f, detail::bipolar("crossFm", "Cross FM", 0.0f)),
    detail::mutates(0.15f, detail::amount("unvoiced", "Unvoiced", 0.0f)),
    detail::choice("tractMode", "Tract mode", choices::tractMode, 0, false),
    detail::choice("filterRouting", "Filter routing", choices::filterRouting, 0, false),
    detail::choice("filter2Type", "Filter 2", choices::filter2Type, 0, false),
    detail::mutates(0.2f, detail::ranged("filter2Cutoff", "Filter 2 cutoff", 2.0f, 256.0f, 24.0f, Unit::harmonic, 0.0f)),
    detail::mutates(0.2f, detail::amount("filter2Res", "Filter 2 res", 0.30f)),
    detail::mutates(0.15f, detail::amount("filterMix", "Filter mix", 0.50f)),
    detail::mutates(0.15f, detail::amount("air", "Air", 0.08f)),
    detail::bipolar("glideCurve", "Glide curve", 0.0f, false),
}};

#undef TF_MOD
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
        if (p.key.empty() || p.name.empty()) return false;
        if (!(p.min < p.max)) return false;
        if (p.def < p.min || p.def > p.max) return false;
        if (p.skew < 0.0f) return false;
        if (p.skew == 0.0f && p.min <= 0.0f) return false;
        if (p.kind != ParamKind::continuous && p.choices.size() != static_cast<std::size_t>(p.max) + 1) return false;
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
}
static_assert(detail::tableIsValid(), "parameter table is inconsistent");
static_assert(detail::automatableCount() <= 64, "Live shows an empty device panel above 64 automatable parameters");
static_assert(static_cast<int>(ParamId::macro8) == 7 && spec(ParamId::macro8).key == "macro8",
              "the eight macros are the first eight parameters");
static_assert(spec(ParamId::mod6Swing).key == "mod6Swing" && spec(modParam(2, ModField::depth)).key == "mod3Depth",
              "modulator layout");
static_assert(spec(modParam(0, ModField::loop)).key == "mod1Loop" &&
                  spec(modParam(0, ModField::feel)).key == "mod1Feel" &&
                  spec(modParam(3, ModField::speed)).key == "mod4Speed" &&
                  spec(modParam(5, ModField::swing)).key == "mod6Swing",
              "modulator layout");
static_assert(spec(ParamId::mod2On).key == "mod2On" && spec(ParamId::playMode).key == "playMode", "modulator layout");
static_assert(spec(modParam(5, ModField::hz)).key == "mod6Hz" && spec(ParamId::mod1On).key == "mod1On",
              "modulator layout");
static_assert(spec(ParamId::quality).key == "quality", "kParams order must match ParamId");
static_assert(spec(ParamId::reach).key == "reach" && spec(ParamId::beatLock).key == "beatLock", "kParams order");
static_assert(spec(ParamId::weight).key == "weight" && spec(ParamId::width).key == "width", "kParams order");
static_assert(spec(ParamId::sculpt).key == "sculpt" && spec(ParamId::sculptMode).key == "sculptMode", "kParams order");
static_assert(spec(ParamId::fit).key == "fit" && spec(ParamId::glide).key == "glide", "kParams order");
static_assert(spec(ParamId::aModel).key == "aModel" && spec(ParamId::spread).key == "spread", "kParams order");
static_assert(spec(ParamId::filterType).key == "filterType" && spec(ParamId::filterPos).key == "filterPos",
              "kParams order");
static_assert(spec(ParamId::subWarmth).key == "subWarmth" && spec(ParamId::ampVelocity).key == "ampVelocity",
              "kParams order");
static_assert(spec(ParamId::octave).key == "octave", "kParams order");
static_assert(spec(ParamId::reeseCross).key == "reeseCross" && spec(ParamId::glideCurve).key == "glideCurve",
              "kParams order");
static_assert(kFbCycles.size() == choices::fbTime.size());
static_assert(kBeatLockQuarters.size() == choices::beatLock.size());
static_assert(kModRateQuarters.size() == choices::modRate.size());
static_assert(choices::modFeel.size() == hba::dsp::kLaneFeelFactors.size());
static_assert(kModRateQuarters[static_cast<std::size_t>(spec(ParamId::mod1Rate).def)] == 0.5 &&
                  kModRateQuarters[static_cast<std::size_t>(spec(ParamId::mod2Rate).def)] == 1.0 &&
                  kModRateQuarters[static_cast<std::size_t>(spec(ParamId::mod3Rate).def)] == 0.5 &&
                  kModRateQuarters[static_cast<std::size_t>(spec(ParamId::mod4Rate).def)] == 2.0 &&
                  kModRateQuarters[static_cast<std::size_t>(spec(ParamId::mod5Rate).def)] == 2.0 &&
                  kModRateQuarters[static_cast<std::size_t>(spec(ParamId::mod6Rate).def)] == 8.0,
              "the modulators' default lengths");
static_assert(kLaneRatios.size() == choices::modRatio.size());
static_assert(choices::modFollow.size() == static_cast<std::size_t>(kModCount) + 1);
static_assert(choices::modShape.size() == static_cast<std::size_t>(ModShape::adsr) + 1);
static_assert(static_cast<int>(ModShape::adsr) == static_cast<int>(hba::dsp::LaneWaveform::adsr));

// Real parameter values, indexed by ParamId. Choices and toggles hold their index.
struct Params {
    std::array<float, kParamCount> values {};

    constexpr float operator[](ParamId id) const { return values[static_cast<std::size_t>(id)]; }
    constexpr float& operator[](ParamId id) { return values[static_cast<std::size_t>(id)]; }
    constexpr int choice(ParamId id) const { return static_cast<int>((*this)[id] + 0.5f); }
    constexpr bool on(ParamId id) const { return (*this)[id] >= 0.5f; }

    static constexpr Params defaults() {
        Params p;
        for (std::size_t i = 0; i < kParams.size(); ++i) p.values[i] = kParams[i].def;
        return p;
    }
};

std::optional<ParamId> findParam(std::string_view key);

// Normalised 0..1 position <-> real value. Choices and toggles snap to steps.
float toNormalised(const ParamSpec& spec, float real);
float fromNormalised(const ParamSpec& spec, float normalised);
float clampToRange(const ParamSpec& spec, float real);

// "72 %", "+7.2 ct", "100 Hz", "æ", "On".
std::string formatValue(const ParamSpec& spec, float real);
// A typed value, read the way formatValue writes it ("72 %", "72", "+7.2 ct", "2.4k", "350 ms", "0.5 s",
// "-3 dB", "×12", "45°", a choice's name, "On"). Clamped to the range; nothing if it cannot be read.
std::optional<float> parseValueText(const ParamSpec& spec, std::string_view text);
}
