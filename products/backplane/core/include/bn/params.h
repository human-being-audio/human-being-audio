// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Backplane parameter table: single source of truth for the engine, JUCE host parameters,
// studio kit UI, modulation destinations, and preset JSON.
#pragma once

#include <hba/core/automation.h>

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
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

namespace bn {

// The host sees the parameters in banks of eight (Push and Live's Configure page through them): the macros;
// the splitter, performance XY and output; lanes A, B and C; lane widths, bus feedback and master tone;
// the guardrails, Motion and slot-2 Character A/B; slot-2 Character C, mute, solo and LUT drive.
// A lane carries one splitter output per mode: A is Sines / Low / Sub / Bus A, B is Transients / Mid / Upper Mid /
// Bus B, C is Noise / High / Upper Side / Bus C. The static_asserts after kParams pin each bank.
enum class ParamId : std::uint8_t {
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    splitMode,
    splitFocus,
    splitLowHz,
    splitHighHz,
    perfX,
    perfY,
    mix,
    outputGain,

    laneAMod1,
    laneAAmt1,
    laneATone1,
    laneAChar1,
    laneAMod2,
    laneAAmt2,
    laneATone2,
    laneAGain,

    laneBMod1,
    laneBAmt1,
    laneBTone1,
    laneBChar1,
    laneBMod2,
    laneBAmt2,
    laneBTone2,
    laneBGain,

    laneCMod1,
    laneCAmt1,
    laneCTone1,
    laneCChar1,
    laneCMod2,
    laneCAmt2,
    laneCTone2,
    laneCGain,

    laneAWidth,
    laneBWidth,
    laneCWidth,
    busFeedback,
    filterHz,
    filterRes,
    toneTilt,
    width,

    filterMode,
    subShield,
    subSplit,
    limit,
    ceiling,
    motion,
    laneAChar2,
    laneBChar2,

    laneCChar2,
    laneAMute,
    laneBMute,
    laneCMute,
    laneASolo,
    laneBSolo,
    laneCSolo,
    curveDrive,

    quality,
    auditionLoop,

    mod1On,
    mod1Mode,
    mod1Rate,
    mod1Feel,
    mod1Speed,
    mod1Swing,
    mod1Phase,
    mod1Depth,
    mod1Shape,
    mod1Hz,
    mod1Sustain,
    mod1Loop,
    mod1Follow,
    mod1Ratio,

    mod2On,
    mod2Mode,
    mod2Rate,
    mod2Feel,
    mod2Speed,
    mod2Swing,
    mod2Phase,
    mod2Depth,
    mod2Shape,
    mod2Hz,
    mod2Sustain,
    mod2Loop,
    mod2Follow,
    mod2Ratio,

    mod3On,
    mod3Mode,
    mod3Rate,
    mod3Feel,
    mod3Speed,
    mod3Swing,
    mod3Phase,
    mod3Depth,
    mod3Shape,
    mod3Hz,
    mod3Sustain,
    mod3Loop,
    mod3Follow,
    mod3Ratio,

    mod4On,
    mod4Mode,
    mod4Rate,
    mod4Feel,
    mod4Speed,
    mod4Swing,
    mod4Phase,
    mod4Depth,
    mod4Shape,
    mod4Hz,
    mod4Sustain,
    mod4Loop,
    mod4Follow,
    mod4Ratio,

    mod5On,
    mod5Mode,
    mod5Rate,
    mod5Feel,
    mod5Speed,
    mod5Swing,
    mod5Phase,
    mod5Depth,
    mod5Shape,
    mod5Hz,
    mod5Sustain,
    mod5Loop,
    mod5Follow,
    mod5Ratio,

    mod6On,
    mod6Mode,
    mod6Rate,
    mod6Feel,
    mod6Speed,
    mod6Swing,
    mod6Phase,
    mod6Depth,
    mod6Shape,
    mod6Hz,
    mod6Sustain,
    mod6Loop,
    mod6Follow,
    mod6Ratio,

    count
};

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);
inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 6;
inline constexpr int kModSlotCount = 32;
inline constexpr int kModStride = 14;
inline constexpr int kLaneCount = 3;
inline constexpr int kSlotsPerLane = 2;

enum class ModField : int {
    on = 0,
    mode = 1,
    rate = 2,
    feel = 3,
    speed = 4,
    swing = 5,
    phase = 6,
    depth = 7,
    shape = 8,
    hz = 9,
    sustain = 10,
    loop = 11,
    follow = 12,
    ratio = 13,
};

constexpr ParamId macroParam(int index) { return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + index); }

constexpr ParamId modParam(int mod, ModField field) {
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + mod * kModStride + static_cast<int>(field));
}

constexpr ParamId laneModParam(int lane, int slot) {
    constexpr std::array<std::array<ParamId, 2>, 3> kTable{{
        {ParamId::laneAMod1, ParamId::laneAMod2},
        {ParamId::laneBMod1, ParamId::laneBMod2},
        {ParamId::laneCMod1, ParamId::laneCMod2},
    }};
    return kTable[static_cast<std::size_t>(lane < 0 ? 0 : (lane > 2 ? 2 : lane))]
                 [static_cast<std::size_t>(slot <= 0 ? 0 : 1)];
}

constexpr ParamId laneAmtParam(int lane, int slot) {
    constexpr std::array<std::array<ParamId, 2>, 3> kTable{{
        {ParamId::laneAAmt1, ParamId::laneAAmt2},
        {ParamId::laneBAmt1, ParamId::laneBAmt2},
        {ParamId::laneCAmt1, ParamId::laneCAmt2},
    }};
    return kTable[static_cast<std::size_t>(lane < 0 ? 0 : (lane > 2 ? 2 : lane))]
                 [static_cast<std::size_t>(slot <= 0 ? 0 : 1)];
}

constexpr ParamId laneToneParam(int lane, int slot) {
    constexpr std::array<std::array<ParamId, 2>, 3> kTable{{
        {ParamId::laneATone1, ParamId::laneATone2},
        {ParamId::laneBTone1, ParamId::laneBTone2},
        {ParamId::laneCTone1, ParamId::laneCTone2},
    }};
    return kTable[static_cast<std::size_t>(lane < 0 ? 0 : (lane > 2 ? 2 : lane))]
                 [static_cast<std::size_t>(slot <= 0 ? 0 : 1)];
}

constexpr ParamId laneCharParam(int lane, int slot) {
    constexpr std::array<std::array<ParamId, 2>, 3> kTable{{
        {ParamId::laneAChar1, ParamId::laneAChar2},
        {ParamId::laneBChar1, ParamId::laneBChar2},
        {ParamId::laneCChar1, ParamId::laneCChar2},
    }};
    return kTable[static_cast<std::size_t>(lane < 0 ? 0 : (lane > 2 ? 2 : lane))]
                 [static_cast<std::size_t>(slot <= 0 ? 0 : 1)];
}

constexpr ParamId laneGainParam(int lane) {
    constexpr std::array<ParamId, 3> kTable{ParamId::laneAGain, ParamId::laneBGain, ParamId::laneCGain};
    return kTable[static_cast<std::size_t>(lane < 0 ? 0 : (lane > 2 ? 2 : lane))];
}

constexpr ParamId laneWidthParam(int lane) {
    constexpr std::array<ParamId, 3> kTable{ParamId::laneAWidth, ParamId::laneBWidth, ParamId::laneCWidth};
    return kTable[static_cast<std::size_t>(lane < 0 ? 0 : (lane > 2 ? 2 : lane))];
}

constexpr ParamId laneMuteParam(int lane) {
    constexpr std::array<ParamId, 3> kTable{ParamId::laneAMute, ParamId::laneBMute, ParamId::laneCMute};
    return kTable[static_cast<std::size_t>(lane < 0 ? 0 : (lane > 2 ? 2 : lane))];
}

constexpr ParamId laneSoloParam(int lane) {
    constexpr std::array<ParamId, 3> kTable{ParamId::laneASolo, ParamId::laneBSolo, ParamId::laneCSolo};
    return kTable[static_cast<std::size_t>(lane < 0 ? 0 : (lane > 2 ? 2 : lane))];
}

enum class SplitMode : int { stn = 0, threeBand = 1, msSub = 2, parallel = 3 };

enum class ModuleKind : int {
    bypass = 0,
    lutAdaa = 1,
    loopbackFm = 2,
    schumannPll = 3,
    rattleSav = 4,
    zPlane = 5,
    postP1 = 6,
    spiceAdaa = 7,
    transientChirp = 8,
    bodeShift = 9,
    rateFollow = 10,
    phaser12 = 11,
    count
};

enum class FilterMode : int { lowpass = 0, bandpass = 1, highpass = 2, notch = 3 };
enum class QualityMode : int { fast1x = 0, studio2x = 1, ultra4x = 2 };
enum class AuditionLoop : int { off = 0, neuroBass = 1, drumBreak = 2, choirPad = 3, pluckArp = 4 };

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

inline constexpr std::array<std::string_view, 2> kToggleChoices{"Off", "On"};
inline constexpr std::array<std::string_view, 4> kSplitModeChoices{"STN", "3-Band", "M/S + Sub", "Parallel"};
inline constexpr std::array<std::string_view, 12> kModuleChoices{
    "Bypass",  "LUT-ADAA",    "Loopback FM", "Schumann PLL", "Rattle SAV", "Z-Plane",
    "Post-P1", "Pedal Drive", "Trans Chirp", "Bode Shift",   "Key Crush",  "12-Pole Phaser"};
inline constexpr std::array<std::string_view, 12> kModuleShortNames{"BYP", "LUT", "LFM", "PLL", "SAV", "ZPL",
                                                                    "PP1", "PDL", "CHP", "BOD", "CRS", "PHS"};
inline constexpr std::array<std::string_view, 4> kFilterModeChoices{"Lowpass", "Bandpass", "Highpass", "Notch"};
inline constexpr std::array<std::string_view, 3> kQualityChoices{"1x Fast", "2x Studio", "4x Ultra"};
inline constexpr std::array<std::string_view, 5> kAuditionLoopChoices{"Off", "Neuro Bass", "Drum Break", "Choir Pad",
                                                                      "Pluck Arp"};

inline constexpr std::array<std::string_view, 5> kModModeChoices{"Sync", "Retrig", "Envelope", "Free", "Free R"};
inline constexpr std::array<std::string_view, 11> kModRateChoices{
    "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32"};
inline constexpr std::array<double, 11> kModRateQuarters{128.0, 64.0, 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125};
inline constexpr std::array<std::string_view, 3> kModFeelChoices{"Straight", "Dotted", "Triplet"};
inline constexpr std::array<std::string_view, 9> kModShapeChoices{"Sine", "Triangle", "Ramp Up", "Ramp Down", "Square",
                                                                  "S&H",  "Custom",   "Drift",   "ADSR"};
inline constexpr std::array<std::string_view, 7> kModFollowChoices{"Own",   "Mod 1", "Mod 2", "Mod 3",
                                                                   "Mod 4", "Mod 5", "Mod 6"};
inline constexpr std::array<std::string_view, 7> kModRatioChoices = hba::dsp::kLaneRatioLabels;

struct ModuleLabels {
    std::string_view amt;
    std::string_view tone;
    std::string_view character;
};

constexpr ModuleLabels moduleLabels(ModuleKind kind) noexcept {
    switch (kind) {
    case ModuleKind::bypass:
        return {"Amt", "Tone", "Char"};
    case ModuleKind::lutAdaa:
        return {"Drive", "Bias", "Mix"};
    case ModuleKind::loopbackFm:
        return {"FM Index", "Delay", "Damp"};
    case ModuleKind::schumannPll:
        return {"Lock", "Ratio", "Chaos"};
    case ModuleKind::rattleSav:
        return {"Rattle", "Pitch", "Stiff"};
    case ModuleKind::zPlane:
        return {"Morph", "Shift", "Res"};
    case ModuleKind::postP1:
        return {"Drive", "Cutoff", "Topology"};
    case ModuleKind::spiceAdaa:
        return {"Drive", "Voicing", "Fold"};
    case ModuleKind::transientChirp:
        return {"Punch", "Chirp Hz", "Dispersion"};
    case ModuleKind::bodeShift:
        return {"Mix", "Shift Hz", "Spread/FB"};
    case ModuleKind::rateFollow:
        return {"Crush", "Clock", "Bits"};
    case ModuleKind::phaser12:
        return {"Depth", "Center", "Feedback"};
    case ModuleKind::count:
        break;
    }
    return {"Amt", "Tone", "Char"};
}

constexpr std::string_view laneRoleName(SplitMode mode, int lane) noexcept {
    switch (mode) {
    case SplitMode::stn:
        return lane == 0 ? "SINES" : (lane == 1 ? "TRANSIENTS" : "NOISE");
    case SplitMode::threeBand:
        return lane == 0 ? "LOW" : (lane == 1 ? "MID" : "HIGH");
    case SplitMode::msSub:
        return lane == 0 ? "SUB" : (lane == 1 ? "UPPER MID" : "UPPER SIDE");
    case SplitMode::parallel:
        return lane == 0 ? "BUS A" : (lane == 1 ? "BUS B" : "BUS C");
    }
    return "LANE";
}

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Unit : std::uint8_t { none, percent, degrees, dB, hz, speed };
// How a route moves a parameter: the shared matrix's scales (hba/core/modulation.h).
using hba::core::ModScale;

struct ParamSpec {
    std::string_view key;
    std::string_view name;
    ParamKind kind;
    float min;
    float max;
    float def;
    float skew; // 0 = true log scale (min > 0), 1 = linear, else power skew
    Unit unit;
    std::span<const std::string_view> choices;
    bool featured = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    // Share of its range Mutate may move it by at 100% (0: Mutate leaves it alone).
    float mutate = 0.0f;
    bool automatable = true;
};

namespace detail {
constexpr ParamSpec mutates(ParamSpec s, float share) {
    s.mutate = share;
    return s;
}
constexpr ParamSpec cont(std::string_view key, std::string_view name, float min, float max, float def, float skew,
                         Unit unit, bool featured = true, ModScale mod = ModScale::automatic, float modReach = 0.0f) {
    return {key, name, ParamKind::continuous, min, max, def, skew, unit, {}, featured, mod, modReach};
}

constexpr ParamSpec tog(std::string_view key, std::string_view name, bool def, bool featured = true) {
    return {key,  name,       ParamKind::toggle, 0.0f,     1.0f,           def ? 1.0f : 0.0f,
            1.0f, Unit::none, kToggleChoices,    featured, ModScale::none, 0.0f};
}

template <std::size_t N>
constexpr ParamSpec pick(std::string_view key, std::string_view name, const std::array<std::string_view, N>& choices,
                         int def, bool featured = true) {
    return {key,
            name,
            ParamKind::choice,
            0.0f,
            static_cast<float>(N - 1),
            static_cast<float>(def),
            1.0f,
            Unit::none,
            choices,
            featured,
            ModScale::none,
            0.0f};
}
} // namespace detail

namespace detail {
inline constexpr hba::core::LaneDesign kLaneDesign{.hzFloor = hba::dsp::kLaneFloorHz};
inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>(kLaneDesign);
inline constexpr std::array<hba::core::LaneField, 14> kLaneOrder{
    hba::core::LaneField::on,     hba::core::LaneField::mode,    hba::core::LaneField::rate,
    hba::core::LaneField::feel,   hba::core::LaneField::speed,   hba::core::LaneField::swing,
    hba::core::LaneField::phase,  hba::core::LaneField::depth,   hba::core::LaneField::shape,
    hba::core::LaneField::hz,     hba::core::LaneField::sustain, hba::core::LaneField::loop,
    hba::core::LaneField::follow, hba::core::LaneField::ratio};

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    const auto choice = static_cast<int>(row.def);
    switch (row.field) {
    case F::on:
    case F::loop:
        return tog(row.key, row.name, row.def != 0.0f, false);
    case F::mode:
        return pick(row.key, row.name, kModModeChoices, choice, false);
    case F::rate:
        return pick(row.key, row.name, kModRateChoices, choice, false);
    case F::feel:
        return pick(row.key, row.name, kModFeelChoices, choice, false);
    case F::shape:
        return pick(row.key, row.name, kModShapeChoices, choice, false);
    case F::follow:
        return pick(row.key, row.name, kModFollowChoices, choice, false);
    case F::ratio:
        return pick(row.key, row.name, kModRatioChoices, choice, false);
    case F::speed:
        return cont(row.key, row.name, row.min, row.max, row.def, 0.0f, Unit::speed, false, ModScale::octaves, 2.0f);
    case F::swing:
        return cont(row.key, row.name, row.min, row.max, row.def, 1.0f, Unit::percent, false, ModScale::linear,
                    row.max - row.min);
    case F::phase:
        return cont(row.key, row.name, row.min, row.max, row.def, 1.0f, Unit::degrees, false, ModScale::wrap, 180.0f);
    case F::depth:
        return cont(row.key, row.name, row.min, row.max, row.def, 1.0f, Unit::percent, false, ModScale::linear, 1.0f);
    case F::hz:
        return cont(row.key, row.name, row.min, row.max, row.def, 0.0f, Unit::hz, false, ModScale::octaves, 3.0f);
    case F::sustain:
        return cont(row.key, row.name, row.min, row.max, row.def, 1.0f, Unit::percent, false, ModScale::none, 0.0f);
    }
    return {};
}

constexpr auto lane(int m, const hba::core::LaneDefaults& defaults) {
    return hba::core::writeLane<ParamSpec>(
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, kLaneOrder, defaults, kLaneDesign), laneSpec);
}
} // namespace detail

namespace detail {
inline constexpr ParamSpec kFixedRows[]{
    detail::cont("macro1", "Macro 1", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro2", "Macro 2", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro3", "Macro 3", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro4", "Macro 4", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro5", "Macro 5", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro6", "Macro 6", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro7", "Macro 7", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro8", "Macro 8", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),

    detail::pick("splitMode", "Split Mode", kSplitModeChoices, 0, true),
    detail::mutates(
        detail::cont("splitFocus", "Split Focus", 0.0f, 1.0f, 0.55f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
        0.30f),
    detail::mutates(
        detail::cont("splitLowHz", "Low Split", 40.0f, 800.0f, 180.0f, 0.0f, Unit::hz, true, ModScale::octaves, 2.5f),
        0.20f),
    detail::mutates(detail::cont("splitHighHz", "High Split", 800.0f, 12000.0f, 2400.0f, 0.0f, Unit::hz, true,
                                 ModScale::octaves, 2.5f),
                    0.20f),
    detail::cont("perfX", "Morph X", -1.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("perfY", "Morph Y", -1.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("mix", "Mix", 0.0f, 1.0f, 1.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("outputGain", "Output", -24.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f),

    detail::pick("laneAMod1", "Lane A Mod 1", kModuleChoices, 1, true),
    detail::mutates(
        detail::cont("laneAAmt1", "Lane A Amt 1", 0.0f, 1.0f, 0.42f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
        0.30f),
    detail::mutates(detail::cont("laneATone1", "Lane A Tone 1", 0.0f, 1.0f, 0.50f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::mutates(detail::cont("laneAChar1", "Lane A Char 1", 0.0f, 1.0f, 0.72f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::pick("laneAMod2", "Lane A Mod 2", kModuleChoices, 5, true),
    detail::mutates(
        detail::cont("laneAAmt2", "Lane A Amt 2", 0.0f, 1.0f, 0.32f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
        0.30f),
    detail::mutates(detail::cont("laneATone2", "Lane A Tone 2", 0.0f, 1.0f, 0.45f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::mutates(
        detail::cont("laneAGain", "Lane A Gain", -24.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f),
        0.15f),

    detail::pick("laneBMod1", "Lane B Mod 1", kModuleChoices, 8, true),
    detail::mutates(
        detail::cont("laneBAmt1", "Lane B Amt 1", 0.0f, 1.0f, 0.45f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
        0.30f),
    detail::mutates(detail::cont("laneBTone1", "Lane B Tone 1", 0.0f, 1.0f, 0.48f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::mutates(detail::cont("laneBChar1", "Lane B Char 1", 0.0f, 1.0f, 0.35f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::pick("laneBMod2", "Lane B Mod 2", kModuleChoices, 7, true),
    detail::mutates(
        detail::cont("laneBAmt2", "Lane B Amt 2", 0.0f, 1.0f, 0.25f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
        0.30f),
    detail::mutates(detail::cont("laneBTone2", "Lane B Tone 2", 0.0f, 1.0f, 0.35f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::mutates(
        detail::cont("laneBGain", "Lane B Gain", -24.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f),
        0.15f),

    detail::pick("laneCMod1", "Lane C Mod 1", kModuleChoices, 9, true),
    detail::mutates(
        detail::cont("laneCAmt1", "Lane C Amt 1", 0.0f, 1.0f, 0.32f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
        0.30f),
    detail::mutates(detail::cont("laneCTone1", "Lane C Tone 1", 0.0f, 1.0f, 0.56f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::mutates(detail::cont("laneCChar1", "Lane C Char 1", 0.0f, 1.0f, 0.25f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::pick("laneCMod2", "Lane C Mod 2", kModuleChoices, 11, true),
    detail::mutates(
        detail::cont("laneCAmt2", "Lane C Amt 2", 0.0f, 1.0f, 0.35f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
        0.30f),
    detail::mutates(detail::cont("laneCTone2", "Lane C Tone 2", 0.0f, 1.0f, 0.52f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::mutates(
        detail::cont("laneCGain", "Lane C Gain", -24.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f),
        0.15f),

    detail::mutates(detail::cont("laneAWidth", "Lane A Width", 0.0f, 2.0f, 0.95f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.25f),
    detail::mutates(detail::cont("laneBWidth", "Lane B Width", 0.0f, 2.0f, 1.00f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.25f),
    detail::mutates(detail::cont("laneCWidth", "Lane C Width", 0.0f, 2.0f, 1.25f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.25f),
    detail::mutates(detail::cont("busFeedback", "Bus Feedback", 0.0f, 0.75f, 0.0f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 0.75f),
                    0.20f),
    detail::mutates(
        detail::cont("filterHz", "Filter", 30.0f, 18000.0f, 16000.0f, 0.0f, Unit::hz, true, ModScale::octaves, 5.0f),
        0.20f),
    detail::mutates(
        detail::cont("filterRes", "Resonance", 0.0f, 0.90f, 0.10f, 1.0f, Unit::percent, true, ModScale::linear, 0.90f),
        0.25f),
    detail::mutates(
        detail::cont("toneTilt", "Tilt", -12.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f), 0.25f),
    detail::mutates(
        detail::cont("width", "Width", 0.0f, 2.0f, 1.00f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f), 0.25f),

    detail::pick("filterMode", "Filter Mode", kFilterModeChoices, 0, true),
    detail::tog("subShield", "Sub Shield", true, true),
    detail::cont("subSplit", "Mono Below", 40.0f, 200.0f, 95.0f, 0.0f, Unit::hz, true, ModScale::octaves, 1.5f),
    detail::tog("limit", "Limiter", true, true),
    detail::cont("ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, 1.0f, Unit::dB, true, ModScale::none),
    detail::mutates(
        detail::cont("motion", "Motion", 0.0f, 1.0f, 1.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f), 0.25f),
    detail::mutates(detail::cont("laneAChar2", "Lane A Char 2", 0.0f, 1.0f, 0.42f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::mutates(detail::cont("laneBChar2", "Lane B Char 2", 0.0f, 1.0f, 0.25f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),

    detail::mutates(detail::cont("laneCChar2", "Lane C Char 2", 0.0f, 1.0f, 0.45f, 1.0f, Unit::percent, true,
                                 ModScale::linear, 1.0f),
                    0.35f),
    detail::tog("laneAMute", "Lane A Mute", false, true),
    detail::tog("laneBMute", "Lane B Mute", false, true),
    detail::tog("laneCMute", "Lane C Mute", false, true),
    detail::tog("laneASolo", "Lane A Solo", false, true),
    detail::tog("laneBSolo", "Lane B Solo", false, true),
    detail::tog("laneCSolo", "Lane C Solo", false, true),
    detail::mutates(
        detail::cont("curveDrive", "LUT Drive", 0.0f, 1.0f, 0.45f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
        0.30f),

    detail::pick("quality", "Quality", kQualityChoices, 1, false),
    detail::pick("auditionLoop", "Audition", kAuditionLoopChoices, 0, false),
};
} // namespace detail

inline constexpr auto kParams = hba::core::hostTable(
    hba::core::joinRows(std::to_array(detail::kFixedRows),
                        detail::lane(0, {.on = 1.0f, .rate = 5, .depth = 0.45f, .hz = 1.2f}),
                        detail::lane(1, {.on = 1.0f, .rate = 6, .depth = 0.35f, .shape = 1, .hz = 2.4f}),
                        detail::lane(2, {.rate = 4, .depth = 0.50f, .shape = 3, .hz = 0.5f}),
                        detail::lane(3, {.rate = 7, .depth = 0.40f, .shape = 7, .hz = 3.0f}),
                        detail::lane(4, {.rate = 8, .depth = 0.50f, .hz = 4.0f}),
                        detail::lane(5, {.rate = 3, .depth = 0.50f, .shape = 6, .hz = 0.25f})),
    {"quality", "auditionLoop"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);

constexpr int countFeatured() {
    int n = 0;
    for (const auto& s : kParams)
        if (s.featured)
            ++n;
    return n;
}
inline constexpr int kFeaturedParamCount = countFeatured();
static_assert(kFeaturedParamCount == 64, "Backplane ships 8 exact banks of 8 featured parameters");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7,
              "Macros 1-8 must occupy host slots 0-7");
static_assert(static_cast<int>(ParamId::mod2On) - static_cast<int>(ParamId::mod1On) == kModStride);
static_assert(static_cast<int>(ParamId::count) == static_cast<int>(ParamId::mod1On) + kModCount * kModStride,
              "The modulators' fields are the last parameters, kModStride apiece, with nothing between them");

constexpr const ParamSpec& spec(ParamId id) { return kParams[static_cast<std::size_t>(id)]; }

namespace detail {
constexpr bool keyIs(ParamId id, std::string_view key) { return spec(id).key == key; }
constexpr bool startsBank(ParamId id, int bank) { return static_cast<int>(id) == 8 * bank; }
} // namespace detail

static_assert(detail::startsBank(ParamId::macro1, 0) && detail::startsBank(ParamId::splitMode, 1) &&
                  detail::startsBank(ParamId::laneAMod1, 2) && detail::startsBank(ParamId::laneBMod1, 3) &&
                  detail::startsBank(ParamId::laneCMod1, 4) && detail::startsBank(ParamId::laneAWidth, 5) &&
                  detail::startsBank(ParamId::filterMode, 6) && detail::startsBank(ParamId::laneCChar2, 7) &&
                  detail::startsBank(ParamId::quality, 8),
              "Each host bank holds eight parameters: a new featured parameter goes in a bank with room, and a "
              "bank that grows past eight pushes every later bank off its page");
static_assert(detail::keyIs(ParamId::macro1, "macro1") && detail::keyIs(ParamId::macro8, "macro8") &&
                  detail::keyIs(ParamId::splitMode, "splitMode") && detail::keyIs(ParamId::outputGain, "outputGain") &&
                  detail::keyIs(ParamId::laneAMod1, "laneAMod1") && detail::keyIs(ParamId::laneAGain, "laneAGain") &&
                  detail::keyIs(ParamId::laneBMod1, "laneBMod1") && detail::keyIs(ParamId::laneBGain, "laneBGain") &&
                  detail::keyIs(ParamId::laneCMod1, "laneCMod1") && detail::keyIs(ParamId::laneCGain, "laneCGain") &&
                  detail::keyIs(ParamId::laneAWidth, "laneAWidth") && detail::keyIs(ParamId::width, "width") &&
                  detail::keyIs(ParamId::filterMode, "filterMode") &&
                  detail::keyIs(ParamId::laneBChar2, "laneBChar2") &&
                  detail::keyIs(ParamId::laneCChar2, "laneCChar2") &&
                  detail::keyIs(ParamId::curveDrive, "curveDrive") && detail::keyIs(ParamId::quality, "quality") &&
                  detail::keyIs(ParamId::auditionLoop, "auditionLoop") && detail::keyIs(ParamId::mod1On, "mod1On") &&
                  detail::keyIs(ParamId::mod6Ratio, "mod6Ratio"),
              "kParams lists the parameters in ParamId order: move the row to match the enum, or the enum to match "
              "the row, so the first and last of every bank line up");

struct Params {
    std::array<float, kParamCount> values{};

    static constexpr Params defaults() noexcept {
        Params p{};
        for (std::size_t i = 0; i < kParamCount; ++i)
            p.values[i] = kParams[i].def;
        return p;
    }

    constexpr float& operator[](ParamId id) noexcept { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept { return values[static_cast<std::size_t>(id)]; }

    constexpr bool on(ParamId id) const noexcept { return values[static_cast<std::size_t>(id)] >= 0.5f; }
    constexpr int choice(ParamId id) const noexcept {
        const auto& s = spec(id);
        const int v = static_cast<int>(values[static_cast<std::size_t>(id)] + 0.5f);
        const int hi = static_cast<int>(s.max + 0.5f);
        return v < 0 ? 0 : (v > hi ? hi : v);
    }

    bool operator==(const Params&) const = default;
};

// The tempos a host can send.
inline constexpr double kMinBpm = 20.0;
inline constexpr double kMaxBpm = 400.0;

// The analysis window lasts as long at every rate, so the bins are as wide in Hz and the hops as long in seconds:
// 2048 points at 44.1 and 48 kHz (half that at 1x Fast), 4096 at 88.2 and 96 kHz, 8192 at 176.4 and 192 kHz.
inline constexpr int kMaxStftSize = 16384;

inline int stftSizeFor(const Params& params, double sampleRate) noexcept {
    const int size = params.choice(ParamId::quality) == static_cast<int>(QualityMode::fast1x) ? 1024 : 2048;
    const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 48000.0;
    const auto octaves = std::lround(std::log2(sr / 48000.0));
    return octaves >= 0 ? size << octaves : size >> -octaves;
}

constexpr int oversampleFactorFor(const Params& params) noexcept {
    const int q = params.choice(ParamId::quality);
    if (q == static_cast<int>(QualityMode::ultra4x))
        return 4;
    if (q == static_cast<int>(QualityMode::studio2x))
        return 2;
    return 1;
}

std::optional<ParamId> findParam(std::string_view key);
float clampValue(const ParamSpec& s, float real);
float toNormalised(const ParamSpec& s, float real);
float fromNormalised(const ParamSpec& s, float normalised);
std::string formatValue(const ParamSpec& s, float real);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace bn
