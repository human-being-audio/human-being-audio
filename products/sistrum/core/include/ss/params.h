// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sistrum canonical parameter catalog: 64 automatable performance parameters + non-automatable voicing, setup & Motion.
#pragma once

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ss {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kMaxVoices = 8;
inline constexpr int kGrooveLanes = 4;
inline constexpr int kGrooveSteps = 32;
inline constexpr int kAutomatableCount = 64;
static_assert(kAutomatableCount <= 64, "Live and Push expose at most 64 automatable host parameters");

using hba::core::ModScale;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t {
    macro,
    matrix,
    cymbal,
    shaker,
    tone,
    envelopes,
    groove,
    space,
    voicing,
    motion,
    setup
};

enum class ParamId : std::uint8_t {
    // Bank 0 (0..7): Performance Macros
    macro1 = 0,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 1 (8..15): 6-Oscillator Schmitt-Trigger Metallic Matrix
    metalBank = 8,
    metalLogic,
    metalFreq,
    metalSpread,
    metalDetune,
    metalBpFreq,
    metalBpQ,
    metalLevel,

    // Bank 2 (16..24): 2D Hammered Bronze Cymbal Plate & Physical Foot-Clutch
    plateAlloy = 16,
    platePitch,
    plateStrike,
    plateStretch,
    plateShimmer,
    plateRivets,
    plateDecay,
    clutchOpen,
    plateLevel,

    // Bank 3 (25..31): Stochastic PhISEM Granular Shaker & Micro-Particle Engine
    shakerModel = 25,
    shakerDensity,
    shakerTone,
    shakerRes,
    shakerFlick,
    shakerDecay,
    shakerLevel,

    // Bank 4 (32..39): Stick Tip Exciter, Air Noise & Spectral Filter Stage
    stickType = 32,
    stickLevel,
    stickHardness,
    airLevel,
    airColor,
    hpCutoff,
    hpRes,
    toneTilt,

    // Bank 5 (40..45): Closed/Open Envelopes, Choke & Velocity Dynamics
    closedDecay = 40,
    openDecay,
    attackMs,
    chokeMs,
    velToOpen,
    velToBright,

    // Bank 6 (46..54): 32-Step 4-Lane Micro-Groove Top-Loop Sequencer
    grooveMode = 46,
    grooveRate,
    grooveSwing,
    grooveHuman,
    grooveHatLen,
    grooveShkLen,
    grooveCymLen,
    grooveMetLen,
    grooveChoke,

    // Bank 7 (55..63): Analog Console Drive, 12-bit Crunch, Overhead Room & Master
    drive = 55,
    crunch,
    transPunch,
    roomMix,
    roomSize,
    stereoWidth,
    pitchTune,
    motion,
    outputGain,

    // Non-automatable Voicing, Kit Mapping, Setup & Motion Speeds
    midiMap = 64,
    bendRange,
    quality,
    panSpread,
    limit,
    ceiling,
    touchPlay,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    // Non-automatable 4 Shared Motion Modulators (13 fields each; Speeds live above)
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

enum class MetalBank : std::uint8_t {
    cluster808 = 0,
    tight606 = 1,
    crMetal = 2,
    fmBell6 = 3,
    steelGrid = 4,
    count = 5
};
enum class MetalLogic : std::uint8_t { sum = 0, xor6 = 1, ringPairs = 2, cmosMux = 3, crossFm = 4, count = 5 };
enum class PlateAlloy : std::uint8_t {
    b20Bronze = 0,
    b8Sheet = 1,
    titaniumDry = 2,
    chinaTrash = 3,
    bellDome = 4,
    count = 5
};
enum class ShakerModel : std::uint8_t {
    eggShaker = 0,
    cabasa = 1,
    tambourine = 2,
    maraca = 3,
    rainstick = 4,
    glassGrit = 5,
    count = 6
};
enum class StickType : std::uint8_t { woodTip = 0, nylonTip = 1, brushWire = 2, rodClick = 3, rimClack = 4, count = 5 };
enum class GrooveMode : std::uint8_t { off = 0, topLoop = 1, latchLoop = 2, count = 3 };
enum class MidiMapMode : std::uint8_t { gmKit = 0, chromatic = 1, singleKit = 2, count = 3 };

namespace choices {
inline constexpr std::array<std::string_view, 5> metalBank{"Analog-6", "Tight-6", "CR-Metal", "Bell-6", "Steel Grid"};
inline constexpr std::array<std::string_view, 5> metalLogic{"Sum", "XOR-6", "Ring Pairs", "CMOS-Mux", "Cross-FM"};
inline constexpr std::array<std::string_view, 5> plateAlloy{"B20 Bronze", "B8 Sheet", "Titanium", "Trash Plate",
                                                            "Bell Dome"};
inline constexpr std::array<std::string_view, 6> shakerModel{"Egg Shaker", "Cabasa",    "Tambourine",
                                                             "Maraca",     "Rainstick", "Glass Grit"};
inline constexpr std::array<std::string_view, 5> stickType{"Wood Tip", "Nylon Tip", "Brush Wire", "Rod Click",
                                                           "Rim Clack"};
inline constexpr std::array<std::string_view, 3> grooveMode{"Off", "Top-Loop", "Latch"};
inline constexpr std::array<std::string_view, 6> grooveRate{"1/8", "1/8T", "1/16", "1/16D", "1/16T", "1/32"};
inline constexpr std::array<std::string_view, 3> midiMap{"GM Kit", "Chromatic", "Single"};
inline constexpr std::array<std::string_view, 4> bendRange{"±2 st", "±7 st", "±12 st", "±24 st"};
inline constexpr std::array<std::string_view, 3> quality{"1×", "2×", "4×"};
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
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
inline constexpr std::array<float, 4> kBendSemitones{2.0f, 7.0f, 12.0f, 24.0f};
inline constexpr std::array<double, 6> kGrooveRateQuarters{
    0.5, 1.0 / 3.0, 0.25, 0.375, 1.0 / 6.0, 0.125,
};
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

struct ParamSpec {
    ParamId id = ParamId::macro1;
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
    float mutate = 0.0f;
    Section section = Section::matrix;
};

namespace detail {

constexpr ParamSpec macro(ParamId id, std::string_view key, std::string_view name) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::continuous,
            .min = 0.0f,
            .max = 1.0f,
            .def = 0.0f,
            .unit = Unit::percent,
            .skew = 1.0f,
            .automatable = true,
            .mod = ModScale::none,
            .section = Section::macro};
}

constexpr ParamSpec rng(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                        Unit unit, float skew, Section sec, float mut = 0.0f, float reach = 0.0f, bool autoFlag = true,
                        ModScale mod = ModScale::automatic) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::continuous,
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

constexpr ParamSpec pct(ParamId id, std::string_view key, std::string_view name, float def, Section sec,
                        float mut = 0.0f, float reach = 1.0f, bool autoFlag = true) {
    return rng(id, key, name, 0.0f, 1.0f, def, Unit::percent, 1.0f, sec, mut, reach, autoFlag, ModScale::automatic);
}

constexpr ParamSpec bip(ParamId id, std::string_view key, std::string_view name, float def, Section sec,
                        float mut = 0.0f, float reach = 1.5f, bool autoFlag = true) {
    return rng(id, key, name, -1.0f, 1.0f, def, Unit::percent, 1.0f, sec, mut, reach, autoFlag, ModScale::automatic);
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

constexpr ParamSpec mutates(float amount, ParamSpec p) {
    p.mutate = amount;
    return p;
}

inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>();

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    ParamSpec s{.id = modParam(row.lane, hba::core::laneField<ModField>(row.field)),
                .key = row.key,
                .name = row.name,
                .min = row.min,
                .max = row.max,
                .def = row.def,
                .automatable = false,
                .mod = ModScale::automatic,
                .section = Section::motion};
    const auto discrete = [&s](ParamKind kind, std::span<const std::string_view> labels) {
        s.kind = kind;
        s.max = static_cast<float>(labels.size() - 1);
        s.choices = labels;
        s.mod = ModScale::none;
    };
    switch (row.field) {
    case F::on:
    case F::loop:
        discrete(ParamKind::toggle, choices::offOn);
        break;
    case F::rate:
        discrete(ParamKind::choice, choices::modRate);
        break;
    case F::shape:
        discrete(ParamKind::choice, choices::modShape);
        break;
    case F::follow:
        discrete(ParamKind::choice, choices::modFollow);
        break;
    case F::ratio:
        discrete(ParamKind::choice, choices::modRatio);
        break;
    case F::mode:
        discrete(ParamKind::choice, choices::modMode);
        break;
    case F::feel:
        discrete(ParamKind::choice, choices::modFeel);
        break;
    case F::phase:
        s.unit = Unit::degrees;
        s.modReach = 180.0f;
        break;
    case F::depth:
        s.unit = Unit::percent;
        s.modReach = 1.0f;
        break;
    case F::hz:
        s.unit = Unit::hz;
        s.skew = 0.0f;
        s.modReach = 2.0f;
        break;
    case F::sustain:
        s.unit = Unit::percent;
        s.modReach = 0.5f;
        break;
    case F::swing:
        s.unit = Unit::percent;
        s.modReach = 0.25f;
        break;
    default:
        break;
    }
    return s;
}

constexpr auto lane(int m, const hba::core::LaneDefaults& defaults) {
    return hba::core::writeLane<ParamSpec>(
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, hba::core::kLaneOrder, defaults), laneSpec);
}

inline constexpr ParamSpec kFixedRows[]{
    // Bank 0 (0..7): Performance Macros
    detail::macro(ParamId::macro1, "macro1", "Macro 1"),
    detail::macro(ParamId::macro2, "macro2", "Macro 2"),
    detail::macro(ParamId::macro3, "macro3", "Macro 3"),
    detail::macro(ParamId::macro4, "macro4", "Macro 4"),
    detail::macro(ParamId::macro5, "macro5", "Macro 5"),
    detail::macro(ParamId::macro6, "macro6", "Macro 6"),
    detail::macro(ParamId::macro7, "macro7", "Macro 7"),
    detail::macro(ParamId::macro8, "macro8", "Macro 8"),

    // Bank 1 (8..15): 6-Oscillator Schmitt-Trigger Metallic Matrix
    detail::ch(ParamId::metalBank, "metalBank", "Metal Bank", choices::metalBank, 0, Section::matrix, 0.0f),
    detail::ch(ParamId::metalLogic, "metalLogic", "Logic Mode", choices::metalLogic, 1, Section::matrix, 0.0f),
    detail::mutates(0.32f, detail::rng(ParamId::metalFreq, "metalFreq", "Metal Freq", 180.0f, 6400.0f, 540.0f, Unit::hz,
                                       0.0f, Section::matrix, 0.0f, 2.5f)),
    detail::mutates(0.35f,
                    detail::pct(ParamId::metalSpread, "metalSpread", "Spread", 0.50f, Section::matrix, 0.0f, 0.90f)),
    detail::mutates(
        0.28f, detail::pct(ParamId::metalDetune, "metalDetune", "Rail Drift", 0.24f, Section::matrix, 0.0f, 0.85f)),
    detail::mutates(0.34f, detail::rng(ParamId::metalBpFreq, "metalBpFreq", "Metal BP", 800.0f, 16000.0f, 7200.0f,
                                       Unit::hz, 0.0f, Section::matrix, 0.0f, 3.0f)),
    detail::mutates(0.28f, detail::rng(ParamId::metalBpQ, "metalBpQ", "Metal Q", 0.4f, 8.0f, 1.6f, Unit::none, 0.0f,
                                       Section::matrix, 0.0f, 2.0f)),
    detail::mutates(0.25f,
                    detail::pct(ParamId::metalLevel, "metalLevel", "Metal Level", 0.78f, Section::matrix, 0.0f, 0.85f)),

    // Bank 2 (16..24): 2D Hammered Bronze Cymbal Plate & Physical Foot-Clutch
    detail::ch(ParamId::plateAlloy, "plateAlloy", "Cymbal Alloy", choices::plateAlloy, 0, Section::cymbal, 0.0f),
    detail::mutates(0.32f, detail::rng(ParamId::platePitch, "platePitch", "Plate Pitch", 140.0f, 1600.0f, 340.0f,
                                       Unit::hz, 0.0f, Section::cymbal, 0.0f, 2.5f)),
    detail::mutates(
        0.36f, detail::pct(ParamId::plateStrike, "plateStrike", "Strike Pos", 0.58f, Section::cymbal, 0.0f, 0.95f)),
    detail::mutates(0.30f, detail::rng(ParamId::plateStretch, "plateStretch", "Hammering", -0.35f, 0.65f, 0.10f,
                                       Unit::percent, 1.0f, Section::cymbal, 0.0f, 0.80f)),
    detail::mutates(
        0.34f, detail::pct(ParamId::plateShimmer, "plateShimmer", "Bronze Swell", 0.42f, Section::cymbal, 0.0f, 0.90f)),
    detail::mutates(
        0.28f, detail::pct(ParamId::plateRivets, "plateRivets", "Rivet Sizzle", 0.16f, Section::cymbal, 0.0f, 0.90f)),
    detail::mutates(0.30f, detail::rng(ParamId::plateDecay, "plateDecay", "Plate Decay", 35.0f, 4800.0f, 620.0f,
                                       Unit::ms, 0.0f, Section::cymbal, 0.0f, 3.0f)),
    detail::mutates(0.26f,
                    detail::pct(ParamId::clutchOpen, "clutchOpen", "Clutch Open", 0.18f, Section::cymbal, 0.0f, 1.0f)),
    detail::mutates(0.25f,
                    detail::pct(ParamId::plateLevel, "plateLevel", "Plate Level", 0.68f, Section::cymbal, 0.0f, 0.85f)),

    // Bank 3 (25..31): Stochastic PhISEM Granular Shaker & Micro-Particle Engine
    detail::ch(ParamId::shakerModel, "shakerModel", "Shaker Body", choices::shakerModel, 0, Section::shaker, 0.0f),
    detail::mutates(
        0.34f, detail::pct(ParamId::shakerDensity, "shakerDensity", "Particles", 0.55f, Section::shaker, 0.0f, 0.90f)),
    detail::mutates(0.32f, detail::rng(ParamId::shakerTone, "shakerTone", "Shaker Tone", 1200.0f, 15000.0f, 6400.0f,
                                       Unit::hz, 0.0f, Section::shaker, 0.0f, 2.5f)),
    detail::mutates(0.28f, detail::rng(ParamId::shakerRes, "shakerRes", "Shell Q", 0.0f, 0.92f, 0.34f, Unit::percent,
                                       1.0f, Section::shaker, 0.0f, 0.80f)),
    detail::mutates(
        0.30f, detail::pct(ParamId::shakerFlick, "shakerFlick", "Wrist Flick", 0.38f, Section::shaker, 0.0f, 0.90f)),
    detail::mutates(0.28f, detail::rng(ParamId::shakerDecay, "shakerDecay", "Shaker Decay", 18.0f, 850.0f, 115.0f,
                                       Unit::ms, 0.0f, Section::shaker, 0.0f, 2.5f)),
    detail::mutates(
        0.26f, detail::pct(ParamId::shakerLevel, "shakerLevel", "Shaker Level", 0.36f, Section::shaker, 0.0f, 0.85f)),

    // Bank 4 (32..39): Stick Tip Exciter, Air Noise & Spectral Filter Stage
    detail::ch(ParamId::stickType, "stickType", "Stick Tip", choices::stickType, 0, Section::tone, 0.0f),
    detail::mutates(0.28f,
                    detail::pct(ParamId::stickLevel, "stickLevel", "Stick Snap", 0.48f, Section::tone, 0.0f, 0.85f)),
    detail::mutates(
        0.30f, detail::pct(ParamId::stickHardness, "stickHardness", "Tip Hardness", 0.56f, Section::tone, 0.0f, 0.90f)),
    detail::mutates(0.28f, detail::pct(ParamId::airLevel, "airLevel", "Air Sizzle", 0.32f, Section::tone, 0.0f, 0.85f)),
    detail::mutates(0.32f, detail::bip(ParamId::airColor, "airColor", "Air Sheen", 0.25f, Section::tone, 0.0f, 1.2f)),
    detail::mutates(0.32f, detail::rng(ParamId::hpCutoff, "hpCutoff", "High-Pass", 120.0f, 10000.0f, 460.0f, Unit::hz,
                                       0.0f, Section::tone, 0.0f, 3.0f)),
    detail::mutates(0.26f, detail::rng(ParamId::hpRes, "hpRes", "HP Knee", 0.0f, 0.85f, 0.18f, Unit::percent, 1.0f,
                                       Section::tone, 0.0f, 0.75f)),
    detail::mutates(0.30f,
                    detail::bip(ParamId::toneTilt, "toneTilt", "Spectral Tilt", 0.06f, Section::tone, 0.0f, 1.2f)),

    // Bank 5 (40..45): Closed/Open Envelopes, Choke & Velocity Dynamics
    detail::mutates(0.28f, detail::rng(ParamId::closedDecay, "closedDecay", "Closed Decay", 12.0f, 420.0f, 68.0f,
                                       Unit::ms, 0.0f, Section::envelopes, 0.0f, 2.5f)),
    detail::mutates(0.28f, detail::rng(ParamId::openDecay, "openDecay", "Open Decay", 120.0f, 3600.0f, 640.0f, Unit::ms,
                                       0.0f, Section::envelopes, 0.0f, 2.5f)),
    detail::rng(ParamId::attackMs, "attackMs", "Attack", 0.2f, 80.0f, 0.8f, Unit::ms, 0.0f, Section::envelopes, 0.0f,
                2.5f),
    detail::rng(ParamId::chokeMs, "chokeMs", "Choke Time", 3.0f, 80.0f, 11.0f, Unit::ms, 0.0f, Section::envelopes, 0.0f,
                2.0f),
    detail::pct(ParamId::velToOpen, "velToOpen", "Vel to Open", 0.35f, Section::envelopes, 0.0f, 0.85f),
    detail::pct(ParamId::velToBright, "velToBright", "Vel to Bright", 0.50f, Section::envelopes, 0.0f, 0.85f),

    // Bank 6 (46..54): 32-Step 4-Lane Micro-Groove Top-Loop Sequencer
    detail::ch(ParamId::grooveMode, "grooveMode", "Groove Mode", choices::grooveMode, 0, Section::groove, 0.0f),
    detail::ch(ParamId::grooveRate, "grooveRate", "Groove Rate", choices::grooveRate, 2, Section::groove, 0.0f),
    detail::pct(ParamId::grooveSwing, "grooveSwing", "Swing", 0.18f, Section::groove, 0.0f, 0.50f),
    detail::pct(ParamId::grooveHuman, "grooveHuman", "Humanize", 0.22f, Section::groove, 0.0f, 0.50f),
    detail::rng(ParamId::grooveHatLen, "grooveHatLen", "Hat Steps", 1.0f, 32.0f, 16.0f, Unit::none, 1.0f,
                Section::groove, 0.0f, 0.0f, true, ModScale::none),
    detail::rng(ParamId::grooveShkLen, "grooveShkLen", "Shaker Steps", 1.0f, 32.0f, 16.0f, Unit::none, 1.0f,
                Section::groove, 0.0f, 0.0f, true, ModScale::none),
    detail::rng(ParamId::grooveCymLen, "grooveCymLen", "Cymbal Steps", 1.0f, 32.0f, 16.0f, Unit::none, 1.0f,
                Section::groove, 0.0f, 0.0f, true, ModScale::none),
    detail::rng(ParamId::grooveMetLen, "grooveMetLen", "Metal Steps", 1.0f, 32.0f, 16.0f, Unit::none, 1.0f,
                Section::groove, 0.0f, 0.0f, true, ModScale::none),
    detail::tog(ParamId::grooveChoke, "grooveChoke", "Auto Choke", true, Section::groove, true),

    // Bank 7 (55..63): Analog Console Drive, 12-bit Crunch, Overhead Room & Master
    detail::mutates(0.28f, detail::pct(ParamId::drive, "drive", "Console Drive", 0.22f, Section::space, 0.0f, 0.90f)),
    detail::mutates(0.24f, detail::pct(ParamId::crunch, "crunch", "12-Bit Clock", 0.0f, Section::space, 0.0f, 0.90f)),
    detail::mutates(0.26f,
                    detail::bip(ParamId::transPunch, "transPunch", "Transient", 0.12f, Section::space, 0.0f, 1.2f)),
    detail::mutates(0.24f,
                    detail::pct(ParamId::roomMix, "roomMix", "Overhead Room", 0.16f, Section::space, 0.0f, 0.90f)),
    detail::mutates(0.22f, detail::pct(ParamId::roomSize, "roomSize", "Room Size", 0.38f, Section::space, 0.0f, 0.85f)),
    detail::mutates(0.22f, detail::rng(ParamId::stereoWidth, "stereoWidth", "Stereo Width", 0.0f, 2.0f, 1.18f,
                                       Unit::percent, 1.0f, Section::space, 0.0f, 1.0f)),
    detail::mutates(0.18f, detail::rng(ParamId::pitchTune, "pitchTune", "Kit Tune", -24.0f, 24.0f, 0.0f,
                                       Unit::semitones, 1.0f, Section::space, 0.0f, 24.0f)),
    detail::pct(ParamId::motion, "motion", "Motion", 1.0f, Section::motion, 0.0f, 1.0f),
    detail::rng(ParamId::outputGain, "outputGain", "Output", -24.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::space, 0.0f,
                18.0f),

    // Non-automatable Voicing, Kit Mapping, Setup & Motion Speeds
    detail::ch(ParamId::midiMap, "midiMap", "MIDI Map", choices::midiMap, 0, Section::voicing, 0.0f, false),
    detail::ch(ParamId::bendRange, "bendRange", "Bend", choices::bendRange, 0, Section::voicing, 0.0f, false),
    detail::ch(ParamId::quality, "quality", "Quality", choices::quality, 1, Section::voicing, 0.0f, false),
    detail::mutates(
        0.20f, detail::pct(ParamId::panSpread, "panSpread", "Kit Spread", 0.34f, Section::space, 0.0f, 0.85f, false)),
    detail::tog(ParamId::limit, "limit", "Limiter", true, Section::space, false),
    detail::rng(ParamId::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.5f, Unit::dB, 1.0f, Section::space, 0.0f, 0.0f,
                false, ModScale::none),
    detail::tog(ParamId::touchPlay, "touchPlay", "Touch Play", false, Section::setup, false),
    detail::rng(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
    detail::rng(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
    detail::rng(ParamId::mod3Speed, "mod3Speed", "Mod 3 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
    detail::rng(ParamId::mod4Speed, "mod4Speed", "Mod 4 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
};

} // namespace detail

inline constexpr std::array<ParamSpec, kParamCount> kParams =
    hba::core::joinRows(std::to_array(detail::kFixedRows), detail::lane(0, {.on = 1.0f, .rate = 5}),
                        detail::lane(1, {.rate = 7, .shape = 1}), detail::lane(2, {.rate = 6, .shape = 7}),
                        detail::lane(3, {.rate = 8, .shape = 8}));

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

constexpr const ParamSpec& spec(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }
constexpr const ParamSpec& specOf(ParamId id) noexcept { return spec(id); }

inline bool isIntegerParam(const ParamSpec& s) noexcept HBA_NONBLOCKING {
    return s.kind != ParamKind::continuous || s.id == ParamId::grooveHatLen || s.id == ParamId::grooveShkLen ||
           s.id == ParamId::grooveCymLen || s.id == ParamId::grooveMetLen;
}

inline constexpr bool isGrooveParam(ParamId id) noexcept {
    switch (id) {
    case ParamId::grooveMode:
    case ParamId::grooveRate:
    case ParamId::grooveSwing:
    case ParamId::grooveHuman:
    case ParamId::grooveHatLen:
    case ParamId::grooveShkLen:
    case ParamId::grooveCymLen:
    case ParamId::grooveMetLen:
    case ParamId::grooveChoke:
        return true;
    default:
        return false;
    }
}

inline float toNormalized(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, !isIntegerParam(s));
}
inline float fromNormalized(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, !isIntegerParam(s));
}
inline float clampValue(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(real))
        return s.def;
    const float clamped = std::clamp(real, s.min, s.max);
    if (isIntegerParam(s))
        return std::round(clamped);
    return clamped;
}

struct Params {
    std::array<float, kParamCount> values{};

    constexpr Params() {
        for (std::size_t i = 0; i < kParamCount; ++i)
            values[i] = kParams[i].def;
    }

    float& operator[](ParamId id) noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    float operator[](ParamId id) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }

    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround(values[static_cast<std::size_t>(id)])), 0,
                          static_cast<int>(s.max));
    }
    bool on(ParamId id) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)] >= 0.5f; }
    bool flag(ParamId id) const noexcept HBA_NONBLOCKING { return on(id); }
};

std::optional<ParamId> findParam(std::string_view key);
std::string formatValue(const ParamSpec& s, float value);
std::optional<float> parseValue(const ParamSpec& s, std::string_view text);

} // namespace ss
