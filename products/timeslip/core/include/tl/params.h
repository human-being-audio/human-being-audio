// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Timeslip's parameter table. Single source of truth for Engine, host APVTS, presets, UI labels and modulation matrix.
#pragma once

#include "tl/timeslip_math.h"
#include "tl/wet_tone.h"

#include <hba/core/automation.h>
#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/filter.h>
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

namespace tl {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;

using hba::core::ModScale;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Section : std::uint8_t { macro, time, bands, gate, tone, output, motion, setup, splice, traces };

enum class ParamId : std::uint8_t {
    // 0..7: Macros (Bank 1 — always first eight automatable parameters)
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // 8..23: Time & Playable Performance Stage (Banks 2 & 3 — 16 controls)
    slot,
    playMode,
    launchQuant,
    releaseQuant,
    cycleLen,
    cycleFeel,
    cycleSpeed,
    cycleSwing,
    cyclePhase,
    timeDepth,
    readMode,
    pitchShift,
    platterInertia,
    declickMs,
    transientKeep,
    scrubOffset,

    // 24..39: Multiband, Stereo Slip, Grain & Gate Master (Banks 4 & 5 — 16 controls)
    multiband,
    lowSplit,
    highSplit,
    lowTime,
    midTime,
    highTime,
    lowScale,
    midScale,
    highScale,
    subMono,
    stereoSlip,
    grainSize,
    grainDensity,
    tapeFlutter,
    gateDepth,
    gateSmooth,

    // 40..47: Gate Bands & Studio Filter (Bank 6 — 8 controls)
    lowGate,
    midGate,
    highGate,
    filterOn,
    filterModel,
    filterCutoff,
    filterRes,
    filterShape,

    // 48..55: Velocity Filter, Drive, Tone & Output (Bank 7 — 8 controls)
    filterVelTrack,
    drive,
    tilt,
    mix,
    inputGain,
    outputGain,
    limit,
    ceiling,

    // 56..63: Envelope Follower & Motion Speeds (Bank 8 — 8 controls; total 64 featured!)
    motion,
    envSens,
    envAttack,
    envRelease,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    // 64..67: Setup
    quality,
    glide,
    envSource,
    midiNotes,

    // 68..119: 4 Motion lanes x 13 non-speed fields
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

    spliceSlot,
    spliceAmount,
    spliceCenter,
    spliceWidth,
    spliceEdge,
    spliceOffset,
    spliceSpread,
    spliceGate,
    padScan,
    airReturn,
    airEdge,
    bodyShift,
    hitTail,
    hitLead,
    traceHead,
    traceDelay,
    traceGlide,

    count
};

inline constexpr int kParamCount = static_cast<int>(ParamId::count);
inline constexpr int kFeaturedCount = 64;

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
    swing,
    count
};
inline constexpr int kModFieldCount = static_cast<int>(ModField::count);
static_assert(hba::core::numbersLaneFields<ModField>(), "ModField follows LaneField numbering");

constexpr ParamId macroParam(int k) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(k, 0, kMacroCount - 1));
}

constexpr ParamId modParam(int mod, ModField field) noexcept {
    const int m = std::clamp(mod, 0, kModCount - 1);
    if (field == ModField::speed)
        return static_cast<ParamId>(static_cast<int>(ParamId::mod1Speed) + m);
    const int base = static_cast<int>(ParamId::mod1On) + m * 13;
    const int idx = static_cast<int>(field);
    return static_cast<ParamId>(base + (idx > static_cast<int>(ModField::speed) ? idx - 1 : idx));
}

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
    bool featured = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    Section section = Section::macro;
    bool automatable = true;
    int versionHint = 1;
};

namespace choices {
constexpr std::array<std::string_view, kActiveFilterModelCount> makeFilterModels() {
    std::array<std::string_view, kActiveFilterModelCount> out{};
    for (int i = 0; i < kActiveFilterModelCount; ++i)
        out[static_cast<std::size_t>(i)] = hba::dsp::kFilterInfo[static_cast<std::size_t>(i)].name;
    return out;
}

inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, kSlotCount> slot{
    "Slot 1", "Slot 2", "Slot 3", "Slot 4",  "Slot 5",  "Slot 6",
    "Slot 7", "Slot 8", "Slot 9", "Slot 10", "Slot 11", "Slot 12",
};
inline constexpr std::array<std::string_view, 14> traceHead{"Tape",  "Live",   "Pad 1",  "Pad 2", "Pad 3",
                                                            "Pad 4", "Pad 5",  "Pad 6",  "Pad 7", "Pad 8",
                                                            "Pad 9", "Pad 10", "Pad 11", "Pad 12"};
inline constexpr std::array<std::string_view, 4> playMode{"Always", "Hold", "Latch", "One-Shot"};
inline constexpr std::array<std::string_view, 6> quant{"Instant", "1/16", "1/8", "1/4", "1/2", "1 Bar"};
inline constexpr std::array<std::string_view, 10> cycleLen{
    "1/8 bar", "1/4 bar", "1/2 bar", "3 beats", "1 bar", "5 beats", "6 beats", "7 beats", "2 bars", "4 bars",
};
inline constexpr auto& cycleFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 4> readMode{"Tape", "Sync Pitch", "Formant", "Freeze Grain"};
inline constexpr std::array<std::string_view, 5> bandScale{"Bypass", "1/2×", "1×", "2×", "Reverse"};
inline constexpr auto filterModel = makeFilterModels();
inline constexpr std::array<std::string_view, 3> quality{"2×", "4×", "8×"};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};
inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{"Sine",    "Triangle", "Saw Up", "Saw Down", "Square",
                                                          "Stepped", "Custom",   "Drift",  "Envelope"};
inline constexpr std::array<std::string_view, 5> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

enum class EnvSource : std::uint8_t { input, sidechain };
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

inline constexpr double kFollowerTimeConstants = 2.302585092994046;
inline constexpr float kCutoffReachOctaves = 8.0f;

namespace detail {
constexpr ParamSpec amount(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                           float reach = 0.0f) {
    return {
        .id = id, .key = key, .name = name, .def = def, .unit = Unit::percent, .modReach = reach, .section = section};
}
constexpr ParamSpec bipolar(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                            float reach = 0.0f) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = -1.0f,
            .def = def,
            .unit = Unit::percent,
            .modReach = reach,
            .section = section};
}
constexpr ParamSpec ranged(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                           Unit unit, float skew, Section section, float reach = 0.0f) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = min,
            .max = max,
            .def = def,
            .unit = unit,
            .skew = skew,
            .modReach = reach,
            .section = section};
}
constexpr ParamSpec choice(ParamId id, std::string_view key, std::string_view name,
                           std::span<const std::string_view> list, int def, Section section, bool featured = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::choice,
            .max = static_cast<float>(list.size() - 1),
            .def = static_cast<float>(def),
            .choices = list,
            .featured = featured,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec toggle(ParamId id, std::string_view key, std::string_view name, bool def, Section section,
                           bool featured = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = choices::offOn,
            .featured = featured,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec setup(ParamSpec s) {
    s.featured = false;
    return s;
}
constexpr ParamSpec unrouted(ParamSpec s) {
    s.mod = ModScale::none;
    return s;
}
constexpr ParamSpec macro(ParamId id, std::string_view key, std::string_view name) {
    return unrouted(amount(id, key, name, 0.0f, Section::macro));
}
constexpr ParamSpec modSpeed(ParamId id, std::string_view key, std::string_view name) {
    return ranged(id, key, name, hba::dsp::kLaneSpeedMin, hba::dsp::kLaneSpeedMax, 1.0f, Unit::ratio, 0.0f,
                  Section::motion, 2.0f);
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
                .featured = false,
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
        s.modReach = row.max - row.min;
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

constexpr std::array<ParamSpec, kParamCount> makeParamTable() {
    using P = ParamId;
    using S = Section;
    constexpr ParamSpec fixed[]{
        // Bank 1: Macros (0..7)
        detail::macro(P::macro1, "macro1", "Macro 1"),
        detail::macro(P::macro2, "macro2", "Macro 2"),
        detail::macro(P::macro3, "macro3", "Macro 3"),
        detail::macro(P::macro4, "macro4", "Macro 4"),
        detail::macro(P::macro5, "macro5", "Macro 5"),
        detail::macro(P::macro6, "macro6", "Macro 6"),
        detail::macro(P::macro7, "macro7", "Macro 7"),
        detail::macro(P::macro8, "macro8", "Macro 8"),

        // Banks 2 & 3: Time & Performance Stage (8..23)
        detail::choice(P::slot, "slot", "Slot", choices::slot, 0, S::time),
        detail::choice(P::playMode, "playMode", "Play Mode", choices::playMode, 0, S::time),
        detail::choice(P::launchQuant, "launchQuant", "Launch", choices::quant, 2, S::time),
        detail::choice(P::releaseQuant, "releaseQuant", "Release", choices::quant, 2, S::time),
        detail::choice(P::cycleLen, "cycleLen", "Length", choices::cycleLen, 4, S::time),
        detail::choice(P::cycleFeel, "cycleFeel", "Feel", choices::cycleFeel, 0, S::time),
        detail::ranged(P::cycleSpeed, "cycleSpeed", "Speed", hba::dsp::kLaneSpeedMin, hba::dsp::kLaneSpeedMax, 1.0f,
                       Unit::ratio, 0.0f, S::time, 2.0f),
        detail::ranged(P::cycleSwing, "cycleSwing", "Swing", static_cast<float>(hba::dsp::kLaneSwingMin),
                       static_cast<float>(hba::dsp::kLaneSwingMax), 0.5f, Unit::percent, 1.0f, S::time, 0.25f),
        detail::ranged(P::cyclePhase, "cyclePhase", "Phase", 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f, S::time, 180.0f),
        detail::bipolar(P::timeDepth, "timeDepth", "Time Depth", 1.0f, S::time, 1.0f),
        detail::choice(P::readMode, "readMode", "Read Mode", choices::readMode, 0, S::time),
        detail::ranged(P::pitchShift, "pitchShift", "Pitch", -24.0f, 24.0f, 0.0f, Unit::semitones, 1.0f, S::time,
                       24.0f),
        detail::ranged(P::platterInertia, "platterInertia", "Inertia", 0.0f, 120.0f, 4.0f, Unit::ms, 2.0f, S::time,
                       60.0f),
        detail::ranged(P::declickMs, "declickMs", "De-Click", 0.5f, 40.0f, 4.0f, Unit::ms, 2.0f, S::time, 20.0f),
        detail::amount(P::transientKeep, "transientKeep", "Transient Keep", 0.0f, S::time, 1.0f),
        detail::bipolar(P::scrubOffset, "scrubOffset", "Scrub", 0.0f, S::time, 1.0f),

        // Banks 4 & 5: Multiband, Stereo Slip, Grain & Gate Master (24..39)
        detail::toggle(P::multiband, "multiband", "Multiband", false, S::bands),
        detail::ranged(P::lowSplit, "lowSplit", "Low Split", 40.0f, 600.0f, 140.0f, Unit::hz, 0.0f, S::bands, 4.0f),
        detail::ranged(P::highSplit, "highSplit", "High Split", 800.0f, 12000.0f, 2800.0f, Unit::hz, 0.0f, S::bands,
                       4.0f),
        detail::bipolar(P::lowTime, "lowTime", "Low Time", 1.0f, S::bands, 1.0f),
        detail::bipolar(P::midTime, "midTime", "Mid Time", 1.0f, S::bands, 1.0f),
        detail::bipolar(P::highTime, "highTime", "High Time", 1.0f, S::bands, 1.0f),
        detail::choice(P::lowScale, "lowScale", "Low Scale", choices::bandScale, 2, S::bands),
        detail::choice(P::midScale, "midScale", "Mid Scale", choices::bandScale, 2, S::bands),
        detail::choice(P::highScale, "highScale", "High Scale", choices::bandScale, 2, S::bands),
        detail::toggle(P::subMono, "subMono", "Sub Mono", false, S::bands),
        detail::bipolar(P::stereoSlip, "stereoSlip", "Stereo Slip", 0.0f, S::bands, 1.0f),
        detail::ranged(P::grainSize, "grainSize", "Grain Size", 12.0f, 140.0f, 42.0f, Unit::ms, 0.0f, S::bands, 2.0f),
        detail::amount(P::grainDensity, "grainDensity", "Grain Shimmer", 0.5f, S::bands, 1.0f),
        detail::amount(P::tapeFlutter, "tapeFlutter", "Flutter", 0.0f, S::bands, 1.0f),
        detail::amount(P::gateDepth, "gateDepth", "Gate Depth", 0.0f, S::gate, 1.0f),
        detail::ranged(P::gateSmooth, "gateSmooth", "Gate Smooth", 0.5f, 40.0f, 3.0f, Unit::ms, 2.0f, S::gate, 20.0f),

        // Bank 6: Gate Bands & Studio Filter (40..47)
        detail::amount(P::lowGate, "lowGate", "Low Gate", 1.0f, S::gate, 1.0f),
        detail::amount(P::midGate, "midGate", "Mid Gate", 1.0f, S::gate, 1.0f),
        detail::amount(P::highGate, "highGate", "High Gate", 1.0f, S::gate, 1.0f),
        detail::toggle(P::filterOn, "filterOn", "Filter On", false, S::tone),
        detail::choice(P::filterModel, "filterModel", "Filter Model", choices::filterModel, 1, S::tone),
        detail::ranged(P::filterCutoff, "filterCutoff", "Cutoff", 20.0f, 20000.0f, 4800.0f, Unit::hz, 0.0f, S::tone,
                       kCutoffReachOctaves),
        detail::amount(P::filterRes, "filterRes", "Resonance", 0.2f, S::tone, 1.0f),
        detail::amount(P::filterShape, "filterShape", "Shape", 0.5f, S::tone, 1.0f),

        // Bank 7: Velocity Filter, Drive, Tone & Output (48..55)
        detail::bipolar(P::filterVelTrack, "filterVelTrack", "Velocity Track", 0.0f, S::tone, 1.0f),
        detail::amount(P::drive, "drive", "Drive", 0.0f, S::tone, 1.0f),
        detail::ranged(P::tilt, "tilt", "Tilt", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f, S::tone, 12.0f),
        detail::amount(P::mix, "mix", "Mix", 1.0f, S::output, 1.0f),
        detail::ranged(P::inputGain, "inputGain", "Input", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::outputGain, "outputGain", "Output", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::toggle(P::limit, "limit", "Limit", true, S::output),
        detail::ranged(P::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, Unit::dB, 1.0f, S::output),

        // Bank 8: Envelope Follower & Motion Speeds (56..63)
        detail::amount(P::motion, "motion", "Motion", 0.6f, S::motion),
        detail::ranged(P::envSens, "envSens", "Env Sens", -12.0f, 24.0f, 6.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::envAttack, "envAttack", "Env Attack", 1.0f, 250.0f, 12.0f, Unit::ms, 0.0f, S::output),
        detail::ranged(P::envRelease, "envRelease", "Env Release", 10.0f, 2000.0f, 200.0f, Unit::ms, 0.0f, S::output),
        detail::modSpeed(P::mod1Speed, "mod1Speed", "Mod 1 Speed"),
        detail::modSpeed(P::mod2Speed, "mod2Speed", "Mod 2 Speed"),
        detail::modSpeed(P::mod3Speed, "mod3Speed", "Mod 3 Speed"),
        detail::modSpeed(P::mod4Speed, "mod4Speed", "Mod 4 Speed"),

        // Setup (64..67)
        detail::setup(detail::choice(P::quality, "quality", "Quality", choices::quality, 1, S::setup)),
        detail::setup(detail::unrouted(
            detail::ranged(P::glide, "glide", "Glide", 0.0f, 700.0f, 40.0f, Unit::ms, 3.0f, S::setup))),
        detail::setup(detail::choice(P::envSource, "envSource", "Env Source", choices::envSource, 0, S::output)),
        detail::setup(detail::toggle(P::midiNotes, "midiNotes", "MIDI Notes", false, S::time)),
    };
    auto splice = std::array{detail::choice(P::spliceSlot, "spliceSlot", "Splice Slot", choices::slot, 3, S::splice),
                             detail::amount(P::spliceAmount, "spliceAmount", "Splice Time", 0.0f, S::splice, 1.0f),
                             detail::amount(P::spliceCenter, "spliceCenter", "Splice Center", 0.875f, S::splice, 1.0f),
                             detail::ranged(P::spliceWidth, "spliceWidth", "Splice Width", 0.02f, 1.0f, 0.25f,
                                            Unit::percent, 1.0f, S::splice, 0.98f),
                             detail::amount(P::spliceEdge, "spliceEdge", "Splice Edge", 0.2f, S::splice, 1.0f),
                             detail::bipolar(P::spliceOffset, "spliceOffset", "Splice Offset", 0.0f, S::splice, 1.0f),
                             detail::bipolar(P::spliceSpread, "spliceSpread", "Splice Spread", 0.0f, S::splice, 1.0f),
                             detail::amount(P::spliceGate, "spliceGate", "Splice Gate", 0.0f, S::splice, 1.0f),
                             detail::ranged(P::padScan, "padScan", "Pad Scan", 0.0f, kSlotCount, 0.0f, Unit::none, 1.0f,
                                            S::splice, kSlotCount)};
    for (auto& row : splice) {
        row.featured = false;
        row.versionHint = row.id == P::padScan ? 3 : 2;
    }
    auto colour = std::array{
        detail::amount(P::airReturn, "airReturn", "Air Return", 0.0f, S::tone, 1.0f),
        detail::ranged(P::airEdge, "airEdge", "Air Edge", 1000.0f, 16000.0f, 8000.0f, Unit::hz, 0.0f, S::tone, 4.0f),
        detail::ranged(P::bodyShift, "bodyShift", "Body Shift", -12.0f, 12.0f, 0.0f, Unit::semitones, 1.0f, S::tone,
                       12.0f)};
    for (auto& row : colour) {
        row.featured = false;
        row.versionHint = 4;
    }
    auto hit = std::array{
        detail::ranged(P::hitTail, "hitTail", "Hit Tail", 12.0f, 1200.0f, 180.0f, Unit::ms, 0.0f, S::gate, 3.0f),
        detail::ranged(P::hitLead, "hitLead", "Hit Lead", 0.0f, 300.0f, 0.0f, Unit::ms, 2.0f, S::gate, 200.0f)};
    for (auto& row : hit) {
        row.featured = false;
        row.versionHint = 5;
    }
    auto traces = std::array{detail::choice(P::traceHead, "traceHead", "Trace Head", choices::traceHead, 0, S::traces),
                             detail::ranged(P::traceDelay, "traceDelay", "Trace Delay", -4.0f, 4.0f, 0.0f, Unit::none,
                                            1.0f, S::traces, 1.0f),
                             detail::ranged(P::traceGlide, "traceGlide", "Trace Glide", 0.0f, 500.0f, 8.0f, Unit::ms,
                                            3.0f, S::traces, 160.0f)};
    for (auto& row : traces) {
        row.featured = false;
        row.versionHint = 6;
    }
    return hba::core::joinRows(std::to_array(fixed), detail::lane(0, {.on = 1.0f, .rate = 5}),
                               detail::lane(1, {.rate = 6, .phase = 90.0f}),
                               detail::lane(2, {.rate = 7, .phase = 180.0f}),
                               detail::lane(3, {.rate = 8, .phase = 270.0f}), splice, colour, hit, traces);
}
} // namespace detail

inline constexpr auto kParams = hba::core::hostTable(detail::makeParamTable(), {"quality", "glide", "envSource"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);
static_assert(kAutomatableCount == 134);
static_assert(static_cast<int>(ParamId::spliceSlot) == 120 && static_cast<int>(ParamId::padScan) == 128,
              "Preserve the original controls and Splice bank in saved automation");

constexpr const ParamSpec& spec(ParamId id) noexcept {
    return kParams[std::min(static_cast<std::size_t>(id), static_cast<std::size_t>(kParamCount) - 1)];
}

namespace detail {
constexpr int featuredCount() {
    int n = 0;
    for (const auto& s : kParams)
        n += s.featured ? 1 : 0;
    return n;
}
constexpr bool tableIsValid() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& s = kParams[i];
        if (s.featured != (i < kFeaturedCount) || static_cast<std::size_t>(s.id) != i || s.key.empty() ||
            s.name.empty())
            return false;
        if (!(s.min < s.max) || s.def < s.min || s.def > s.max || s.skew < 0.0f)
            return false;
        if (s.skew == 0.0f && s.min <= 0.0f)
            return false;
        if (s.kind != ParamKind::continuous && s.choices.size() != static_cast<std::size_t>(s.max) + 1)
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (kParams[j].key == s.key || kParams[j].name == s.name)
                return false;
    }
    return true;
}
} // namespace detail
static_assert(detail::tableIsValid(), "Timeslip parameter table is inconsistent");
static_assert(detail::featuredCount() == kFeaturedCount && kFeaturedCount <= 64,
              "at most 64 featured parameters for Live");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7);

inline float clampValue(const ParamSpec& s, float v) noexcept HBA_NONBLOCKING {
    return hba::core::clampParam(v, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}
inline float toNormalised(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}
inline float fromNormalised(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    const bool hzLow = s.id == ParamId::lowSplit || s.id == ParamId::highSplit || s.id == ParamId::filterCutoff ||
                       s.id == ParamId::airEdge;
    return {s.unit, s.min < 0.0f, hzLow};
}

constexpr bool isSpeedParam(ParamId id) noexcept {
    return id == ParamId::cycleSpeed || (id >= ParamId::mod1Speed && id <= ParamId::mod4Speed);
}

struct Params {
    std::array<float, kParamCount> values{};

    static constexpr Params defaults() noexcept {
        Params p;
        for (std::size_t i = 0; i < kParams.size(); ++i)
            p.values[i] = kParams[i].def;
        return p;
    }

    constexpr float& operator[](ParamId id) noexcept { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept { return values[static_cast<std::size_t>(id)]; }

    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), static_cast<int>(s.min), static_cast<int>(s.max));
    }
    bool on(ParamId id) const noexcept HBA_NONBLOCKING { return (*this)[id] >= 0.5f; }
    void set(ParamId id, float v) noexcept HBA_NONBLOCKING { (*this)[id] = clampValue(spec(id), v); }

    bool operator==(const Params&) const = default;
};

std::optional<ParamId> findParam(std::string_view key);
std::string formatValue(const ParamSpec& s, float real);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace tl
