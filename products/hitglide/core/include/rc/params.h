// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Single source of truth for Hitglide's parameters, choices, ranges, and value formatting.
// Host parameters 0..7 are Macro 1..8. Featured controls come first.
#pragma once

#include <hba/core/automation.h>

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/ballistic.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/pitch.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace rc {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kFeaturedCount = 58; // 58 featured parameters
inline constexpr int kFilterModelCount = hba::dsp::kFilterModelCount;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;
using Shape = hba::dsp::BallisticShape;

inline constexpr double kFollowerTimeConstants = 2.302585092994046; // ln(10) -> 90% settling
inline constexpr float kCutoffMinHz = 20.0f;
inline constexpr float kCutoffMaxHz = 20000.0f;
inline constexpr float kCutoffReachOctaves = 8.0f;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Section : std::uint8_t { macros, trajectory, fusion, capture, filter, space, output, motion };

enum class TriggerMode : std::uint8_t { perform = 0, autoBar = 1, midi = 2, audio = 3 };
enum class CarrierTone : std::uint8_t { pure = 0, growl = 1, saw = 2, metal = 3, matched = 4 };
enum class ChordMode : std::uint8_t { mono = 0, octave = 1, fifth = 2, minor = 3, major = 4, min7 = 5, sus2 = 6 };
enum class ReleaseMode : std::uint8_t { cut = 0, snap = 1, ring = 2 };
enum class CaptureBand : std::uint8_t { full = 0, low = 1, mid = 2, high = 3 };
enum class SubOctave : std::uint8_t { down = 0, unison = 1, up = 2 };
enum class SourceMode : std::uint8_t { automatic = 0, live = 1, internal = 2, sample = 3 };
enum class KitHit : std::uint8_t { snare = 0, rim = 1, hat = 2, clap = 3, cowbell = 4, bell = 5 };
enum class EnvSource : std::uint8_t { input = 0, sidechain = 1 };

constexpr hba::dsp::FilterModel filterModelAt(int index) noexcept {
    return static_cast<hba::dsp::FilterModel>(std::clamp(index, 0, kFilterModelCount - 1));
}

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 5> shape{"Accel", "Rebound", "Arc", "Gravity", "Stutter"};
inline constexpr std::array<std::string_view, 4> trigger{"Perform", "Auto Bar", "MIDI", "Audio"};
inline constexpr std::array<std::string_view, 6> span{"1/4 Beat", "1/2 Beat", "1 Beat", "2 Beats", "1 Bar", "2 Bars"};
inline constexpr std::array<double, 6> spanBeats{0.25, 0.5, 1.0, 2.0, 4.0, 8.0};
inline constexpr std::array<std::string_view, 4> cycle{"1 Bar", "2 Bars", "4 Bars", "8 Bars"};
inline constexpr std::array<double, 4> cycleBeats{4.0, 8.0, 16.0, 32.0};
inline constexpr std::array<std::string_view, 7> startRate{"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32", "Free"};
inline constexpr std::array<double, 6> startRatePerBeat{1.0, 2.0, 3.0, 4.0, 6.0, 8.0};
inline constexpr std::array<std::string_view, 5> carrierTone{"Pure", "Growl", "Saw", "Metal", "Matched"};
inline constexpr std::array<std::string_view, 7> chordMode{"Mono", "Octave", "5th", "Minor", "Major", "Min7", "Sus2"};
inline constexpr std::array<std::string_view, 3> releaseMode{"Cut", "Snap", "Ring"};
inline constexpr std::array<std::string_view, 4> captureBand{"Full", "Low", "Mid", "High"};
inline constexpr std::array<std::string_view, 3> subOctave{"-1 Oct", "Unison", "+1 Oct"};
inline constexpr std::array<std::string_view, 4> source{"Auto", "Live", "Internal", "Sample"};
inline constexpr std::array<std::string_view, 6> kitHit{"Snare", "Rim", "Hat", "Clap", "Cowbell", "Bell"};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};

inline constexpr std::array<std::string_view, kFilterModelCount> filterModel = [] {
    std::array<std::string_view, kFilterModelCount> names{};
    for (int i = 0; i < kFilterModelCount; ++i)
        names[static_cast<std::size_t>(i)] = hba::dsp::filterInfo(filterModelAt(i)).name;
    return names;
}();

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{"Sine",  "Triangle", "Ramp Up", "Ramp Down", "Square",
                                                          "Steps", "Custom",   "Drift",   "ADSR"};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

enum class ParamId : std::uint8_t {
    // Bank 0 (0..7): Macros
    macro1 = 0,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 1 (8..15): Ballistic Trajectory
    shape,
    trigger,
    span,
    cycle,
    startRate,
    startHz,
    curve,
    apex,

    // Bank 2 (16..23): Pitch & Fusion Carrier
    targetNote,
    fineTune,
    fusionDrive,
    carrierTone,
    subLevel,
    subOctave,
    subSplitHz,
    glideMs,

    // Bank 3 (24..31): Capture & PSOLA Grain
    source,
    kitHit,
    captureStart,
    grainWidth,
    grainPitch,
    pitchTrack,
    reverse,
    freeze,

    // Bank 4 (32..39): Filter & Harmonic Sculpt
    filterModel,
    filterCutoff,
    filterRes,
    filterShape,
    filterFusion,
    satDrive,
    character,
    stereoWidth,

    // Bank 5 (40..47): Space, Mix & Live Trigger
    spaceMix,
    spaceDecay,
    spaceDamp,
    dryDuck,
    mix,
    outputGain,
    fire,
    latch,

    // Bank 6 (48..57): Motion, Envelope & Ballistic Expression (58 featured)
    motion,
    envSens,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,
    dynamics,
    chordMode,
    releaseMode,
    captureBand,

    // Setup parameters (non-featured, >= 58)
    subLock,
    envSource,
    envAttack,
    envRelease,
    inputGain,
    limit,
    ceiling,
    mixLock,
    audioThresh,
    internalBpm,
    touchPlay,

    // Motion modulators (4 x 13 fields)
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

inline constexpr int kParamCount = static_cast<int>(ParamId::count);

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

static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7);
static_assert(static_cast<int>(ParamId::shape) == 8 && static_cast<int>(ParamId::targetNote) == 16);
static_assert(static_cast<int>(ParamId::source) == 24 && static_cast<int>(ParamId::filterModel) == 32);
static_assert(static_cast<int>(ParamId::spaceMix) == 40 && static_cast<int>(ParamId::motion) == 48);
static_assert(static_cast<int>(ParamId::subLock) == kFeaturedCount);
static_assert(static_cast<int>(ParamId::mod4Swing) - static_cast<int>(ParamId::mod1On) + 1 ==
              kModCount * kModParamStride);

constexpr ParamId macroParam(int index) noexcept { return static_cast<ParamId>(std::clamp(index, 0, kMacroCount - 1)); }

constexpr ParamId modParam(int mod, ModField field) noexcept {
    const int m = std::clamp(mod, 0, kModCount - 1);
    if (field == ModField::speed)
        return static_cast<ParamId>(static_cast<int>(ParamId::mod1Speed) + m);
    const int f = static_cast<int>(field);
    const int idx = f < static_cast<int>(ModField::speed) ? f : f - 1;
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + m * kModParamStride + idx);
}

constexpr bool isModSpeed(ParamId id) noexcept {
    const int i = static_cast<int>(id);
    return i >= static_cast<int>(ParamId::mod1Speed) && i < static_cast<int>(ParamId::mod1Speed) + kModCount;
}

struct ParamSpec {
    ParamId id{};
    std::string_view key;
    std::string_view name;
    Section section{};
    ParamKind kind{};
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    float skew = 1.0f; // 0 = logarithmic
    Unit unit = Unit::none;
    std::span<const std::string_view> choices{};
    bool featured = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    // Share of its range Mutate may move it by at 100% (0: Mutate leaves it alone).
    float mutate = 0.0f;
    bool automatable = true;
};

constexpr ParamSpec makeCont(ParamId id, std::string_view key, std::string_view name, Section sec, float min, float max,
                             float def, Unit unit = Unit::none, float skew = 1.0f, bool featured = true,
                             ModScale mod = ModScale::automatic, float modReach = 0.0f) {
    return {id, key, name, sec, ParamKind::continuous, min, max, def, skew, unit, {}, featured, mod, modReach};
}

constexpr ParamSpec makeChoice(ParamId id, std::string_view key, std::string_view name, Section sec,
                               std::span<const std::string_view> ch, int def, bool featured = true) {
    return {id,
            key,
            name,
            sec,
            ParamKind::choice,
            0.0f,
            static_cast<float>(ch.size() - 1),
            static_cast<float>(def),
            1.0f,
            Unit::none,
            ch,
            featured,
            ModScale::none};
}

constexpr ParamSpec makeToggle(ParamId id, std::string_view key, std::string_view name, Section sec, bool def,
                               bool featured = true) {
    return {id,   key,        name,           sec,      ParamKind::toggle, 0.0f, 1.0f, def ? 1.0f : 0.0f,
            1.0f, Unit::none, choices::offOn, featured, ModScale::none};
}

constexpr ParamSpec mutates(ParamSpec s, float share) {
    s.mutate = share;
    return s;
}

namespace detail {
inline constexpr hba::core::LaneDesign kLaneDesign{};
inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>(kLaneDesign);

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    ParamSpec s{.id = modParam(row.lane, hba::core::laneField<ModField>(row.field)),
                .key = row.key,
                .name = row.name,
                .section = Section::motion,
                .min = row.min,
                .max = row.max,
                .def = row.def,
                .featured = false,
                .mod = ModScale::none};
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
        s.mod = ModScale::wrap;
        break;
    case F::depth:
        s.unit = Unit::percent;
        s.mod = ModScale::automatic;
        break;
    case F::hz:
        s.unit = Unit::hz;
        s.skew = 0.0f;
        break;
    case F::sustain:
        s.unit = Unit::percent;
        break;
    case F::swing:
        s.unit = Unit::percent;
        break;
    default:
        break;
    }
    return s;
}

constexpr auto lane(int m, const hba::core::LaneDefaults& defaults) {
    return hba::core::writeLane<ParamSpec>(
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, hba::core::kLaneOrder, defaults, kLaneDesign),
        laneSpec);
}
} // namespace detail

namespace detail {
inline constexpr ParamSpec kFixedRows[]{
    // Bank 0 (0..7): Macros
    makeCont(ParamId::macro1, "macro1", "Macro 1", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro2, "macro2", "Macro 2", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro3, "macro3", "Macro 3", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro4, "macro4", "Macro 4", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro5, "macro5", "Macro 5", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro6, "macro6", "Macro 6", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro7, "macro7", "Macro 7", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro8, "macro8", "Macro 8", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),

    // Bank 1 (8..15): Ballistic Trajectory
    mutates(makeChoice(ParamId::shape, "shape", "Shape", Section::trajectory, choices::shape, 0), 0.25f),
    makeChoice(ParamId::trigger, "trigger", "Trigger", Section::trajectory, choices::trigger, 1),
    makeChoice(ParamId::span, "span", "Phrase Span", Section::trajectory, choices::span, 3),
    makeChoice(ParamId::cycle, "cycle", "Auto Cycle", Section::trajectory, choices::cycle, 0),
    makeChoice(ParamId::startRate, "startRate", "Start Rate", Section::trajectory, choices::startRate, 3),
    makeCont(ParamId::startHz, "startHz", "Start Hz", Section::trajectory, 2.0f, 28.0f, 11.6f, Unit::hz, 0.0f),
    mutates(makeCont(ParamId::curve, "curve", "Ballistic Curve", Section::trajectory, -1.0f, 1.0f, 0.25f, Unit::percent,
                     1.0f, true, ModScale::automatic, 1.0f),
            0.35f),
    mutates(makeCont(ParamId::apex, "apex", "Fusion Apex", Section::trajectory, 0.15f, 0.85f, 0.70f, Unit::percent,
                     1.0f, true, ModScale::automatic, 0.35f),
            0.30f),

    // Bank 2 (16..23): Pitch & Fusion Carrier
    makeCont(ParamId::targetNote, "targetNote", "Target Pitch", Section::fusion, 24.0f, 84.0f, 41.0f, Unit::none, 1.0f,
             true, ModScale::automatic, 24.0f),
    mutates(makeCont(ParamId::fineTune, "fineTune", "Fine Tune", Section::fusion, -50.0f, 50.0f, 0.0f, Unit::cents),
            0.25f),
    mutates(makeCont(ParamId::fusionDrive, "fusionDrive", "Fusion Carrier", Section::fusion, 0.0f, 1.0f, 0.62f,
                     Unit::percent),
            0.30f),
    mutates(makeChoice(ParamId::carrierTone, "carrierTone", "Carrier Tone", Section::fusion, choices::carrierTone, 1),
            0.25f),
    mutates(makeCont(ParamId::subLevel, "subLevel", "Sub Anchor", Section::fusion, 0.0f, 1.0f, 0.58f, Unit::percent),
            0.25f),
    makeChoice(ParamId::subOctave, "subOctave", "Sub Octave", Section::fusion, choices::subOctave, 0),
    makeCont(ParamId::subSplitHz, "subSplitHz", "Sub Split", Section::fusion, 50.0f, 220.0f, 115.0f, Unit::hz, 0.0f),
    mutates(makeCont(ParamId::glideMs, "glideMs", "Pitch Glide", Section::fusion, 0.0f, 250.0f, 15.0f, Unit::ms, 2.0f),
            0.25f),

    // Bank 3 (24..31): Capture & PSOLA Grain
    makeChoice(ParamId::source, "source", "Source", Section::capture, choices::source, 0),
    makeChoice(ParamId::kitHit, "kitHit", "Internal Hit", Section::capture, choices::kitHit, 0),
    mutates(makeCont(ParamId::captureStart, "captureStart", "Hit Offset", Section::capture, 0.0f, 150.0f, 0.0f,
                     Unit::ms, 1.6f),
            0.30f),
    mutates(makeCont(ParamId::grainWidth, "grainWidth", "Grain Width", Section::capture, 0.50f, 2.50f, 1.85f,
                     Unit::percent),
            0.30f),
    mutates(makeCont(ParamId::grainPitch, "grainPitch", "Grain Pitch", Section::capture, -24.0f, 24.0f, 0.0f,
                     Unit::semitones, 1.0f, true, ModScale::automatic, 12.0f),
            0.20f),
    mutates(makeCont(ParamId::pitchTrack, "pitchTrack", "Formant Climb", Section::capture, -1.0f, 1.0f, 0.18f,
                     Unit::percent),
            0.30f),
    mutates(makeToggle(ParamId::reverse, "reverse", "Reverse Grain", Section::capture, false), 0.20f),
    makeToggle(ParamId::freeze, "freeze", "Freeze Capture", Section::capture, false),

    // Bank 4 (32..39): Filter & Harmonic Sculpt
    mutates(makeChoice(ParamId::filterModel, "filterModel", "Filter Model", Section::filter, choices::filterModel,
                       static_cast<int>(hba::dsp::FilterModel::ladder12)),
            0.25f),
    mutates(makeCont(ParamId::filterCutoff, "filterCutoff", "Filter Cutoff", Section::filter, kCutoffMinHz,
                     kCutoffMaxHz, 3200.0f, Unit::hz, 0.0f, true, ModScale::automatic, kCutoffReachOctaves),
            0.25f),
    mutates(makeCont(ParamId::filterRes, "filterRes", "Filter Resonance", Section::filter, 0.0f, 0.95f, 0.22f,
                     Unit::percent),
            0.25f),
    mutates(
        makeCont(ParamId::filterShape, "filterShape", "Filter Shape", Section::filter, 0.0f, 1.0f, 0.0f, Unit::percent),
        0.35f),
    mutates(makeCont(ParamId::filterFusion, "filterFusion", "Fusion Sweep", Section::filter, -1.0f, 1.0f, 0.45f,
                     Unit::percent),
            0.30f),
    mutates(makeCont(ParamId::satDrive, "satDrive", "ADAA Drive", Section::filter, 0.0f, 1.0f, 0.35f, Unit::percent),
            0.25f),
    mutates(makeCont(ParamId::character, "character", "Character", Section::filter, 0.0f, 1.0f, 0.22f, Unit::percent),
            0.30f),
    mutates(makeCont(ParamId::stereoWidth, "stereoWidth", "Grain Width L/R", Section::space, 0.0f, 2.0f, 1.15f,
                     Unit::percent),
            0.25f),

    // Bank 5 (40..47): Space, Mix & Live Trigger
    mutates(makeCont(ParamId::spaceMix, "spaceMix", "Space Mix", Section::space, 0.0f, 1.0f, 0.16f, Unit::percent),
            0.25f),
    mutates(makeCont(ParamId::spaceDecay, "spaceDecay", "Space Decay", Section::space, 60.0f, 3600.0f, 480.0f, Unit::ms,
                     0.0f),
            0.25f),
    mutates(makeCont(ParamId::spaceDamp, "spaceDamp", "Space Damp", Section::space, 1200.0f, 18000.0f, 6400.0f,
                     Unit::hz, 0.0f),
            0.25f),
    makeCont(ParamId::dryDuck, "dryDuck", "Dry Duck", Section::output, 0.0f, 1.0f, 0.85f, Unit::percent),
    makeCont(ParamId::mix, "mix", "Mix", Section::output, 0.0f, 1.0f, 1.0f, Unit::percent),
    makeCont(ParamId::outputGain, "outputGain", "Output", Section::output, -18.0f, 12.0f, 0.0f, Unit::dB),
    makeToggle(ParamId::fire, "fire", "Fire Phrase", Section::trajectory, false),
    makeToggle(ParamId::latch, "latch", "Latch Phrase", Section::trajectory, false),

    // Bank 6 (48..57): Motion, Envelope & Ballistic Expression
    mutates(makeCont(ParamId::motion, "motion", "Motion", Section::motion, 0.0f, 1.0f, 1.0f, Unit::percent), 0.25f),
    makeCont(ParamId::envSens, "envSens", "Env Sensitivity", Section::output, -24.0f, 24.0f, 0.0f, Unit::dB),
    makeCont(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed", Section::motion, 0.25f, 4.0f, 1.0f, Unit::none, 0.0f),
    makeCont(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed", Section::motion, 0.25f, 4.0f, 1.0f, Unit::none, 0.0f),
    makeCont(ParamId::mod3Speed, "mod3Speed", "Mod 3 Speed", Section::motion, 0.25f, 4.0f, 1.0f, Unit::none, 0.0f),
    makeCont(ParamId::mod4Speed, "mod4Speed", "Mod 4 Speed", Section::motion, 0.25f, 4.0f, 1.0f, Unit::none, 0.0f),
    mutates(makeCont(ParamId::dynamics, "dynamics", "Ballistic Dynamics", Section::trajectory, -1.0f, 1.0f, 0.0f,
                     Unit::percent, 1.0f, true, ModScale::automatic, 1.0f),
            0.30f),
    mutates(makeChoice(ParamId::chordMode, "chordMode", "Harmonic Chord", Section::fusion, choices::chordMode, 0),
            0.20f),
    mutates(
        makeChoice(ParamId::releaseMode, "releaseMode", "Beat-1 Release", Section::trajectory, choices::releaseMode, 0),
        0.20f),
    makeChoice(ParamId::captureBand, "captureBand", "Detector Band", Section::capture, choices::captureBand, 0),

    // Setup parameters (non-featured, >= 58)
    makeToggle(ParamId::subLock, "subLock", "Mono Sub Lock", Section::fusion, true, false),
    makeChoice(ParamId::envSource, "envSource", "Env Source", Section::output, choices::envSource, 0, false),
    makeCont(ParamId::envAttack, "envAttack", "Env Attack", Section::output, 1.0f, 120.0f, 6.0f, Unit::ms, 0.0f, false,
             ModScale::none),
    makeCont(ParamId::envRelease, "envRelease", "Env Release", Section::output, 20.0f, 1200.0f, 140.0f, Unit::ms, 0.0f,
             false, ModScale::none),
    makeCont(ParamId::inputGain, "inputGain", "Input", Section::output, -18.0f, 18.0f, 0.0f, Unit::dB, 1.0f, false,
             ModScale::none),
    makeToggle(ParamId::limit, "limit", "Limit", Section::output, true, false),
    makeCont(ParamId::ceiling, "ceiling", "Ceiling", Section::output, -12.0f, 0.0f, -0.5f, Unit::dB, 1.0f, false,
             ModScale::none),
    makeToggle(ParamId::mixLock, "mixLock", "Mix Lock", Section::output, false, false),
    makeCont(ParamId::audioThresh, "audioThresh", "Audio Threshold", Section::trajectory, -48.0f, -3.0f, -18.0f,
             Unit::dB, 1.0f, false, ModScale::none),
    makeCont(ParamId::internalBpm, "internalBpm", "Internal BPM", Section::trajectory, 60.0f, 220.0f, 140.0f,
             Unit::none, 1.0f, false, ModScale::none),
    makeToggle(ParamId::touchPlay, "touchPlay", "Touch Play", Section::trajectory, false, false),
};
} // namespace detail

inline constexpr auto kParams =
    hba::core::hostTable(hba::core::joinRows(std::to_array(detail::kFixedRows),
                                             // Motion modulators (4 x 13 fields)
                                             detail::lane(0, {.on = 1.0f, .rate = 5, .hz = 1.0f}),
                                             detail::lane(1, {.on = 1.0f, .rate = 5, .hz = 1.0f}),
                                             detail::lane(2, {.on = 1.0f, .rate = 5, .hz = 1.0f}),
                                             detail::lane(3, {.on = 1.0f, .rate = 5, .hz = 1.0f})),
                         {"mixLock", "touchPlay"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);

consteval bool tableIsValid() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (static_cast<std::size_t>(kParams[i].id) != i)
            return false;
        if (kParams[i].featured != (static_cast<int>(i) < kFeaturedCount))
            return false;
    }
    return true;
}
static_assert(tableIsValid(), "kParams order must match ParamId and put featured params first");

constexpr const ParamSpec& spec(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }

inline float clampParam(const ParamSpec& s, float value) noexcept HBA_NONBLOCKING {
    return hba::core::clampParam(value, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}
inline float clampValue(const ParamSpec& s, float value) noexcept HBA_NONBLOCKING { return clampParam(s, value); }
inline float toNormalised(const ParamSpec& s, float value) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(value, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}
inline float fromNormalised(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    const bool sign = s.min < 0.0f && s.max > 0.0f;
    const bool note = s.unit == Unit::hz && (s.id == ParamId::filterCutoff || s.id == ParamId::subSplitHz);
    return {s.unit, sign, note};
}

// The tempos a host can send.
inline constexpr double kMinBpm = 20.0;
inline constexpr double kMaxBpm = 400.0;

// Shared core helper: converts startRate/startHz/bpm into exact starting pulse frequency in Hz.
inline double resolvedStartHz(int startRateChoice, double startHzFree, double bpm) noexcept HBA_NONBLOCKING {
    const int idx = std::clamp(startRateChoice, 0, static_cast<int>(choices::startRate.size()) - 1);
    if (idx >= static_cast<int>(choices::startRatePerBeat.size()))
        return std::clamp(startHzFree, 2.0, 28.0);
    const double safeBpm = std::clamp(bpm, kMinBpm, kMaxBpm);
    return std::clamp(choices::startRatePerBeat[static_cast<std::size_t>(idx)] * (safeBpm / 60.0), 1.5, 40.0);
}

// Shared core helper: converts targetNote + fineTune into exact Hz.
inline double resolvedTargetHz(double targetNote, double fineTuneCents) noexcept HBA_NONBLOCKING {
    const double midi = std::clamp(targetNote, 24.0, 84.0) + std::clamp(fineTuneCents, -100.0, 100.0) / 100.0;
    return hba::dsp::midiToHz(midi);
}

// Shared core helper: phrase span duration in beats and seconds.
inline double resolvedSpanBeats(int spanChoice) noexcept HBA_NONBLOCKING {
    const int idx = std::clamp(spanChoice, 0, static_cast<int>(choices::spanBeats.size()) - 1);
    return choices::spanBeats[static_cast<std::size_t>(idx)];
}

inline double resolvedCycleBeats(int cycleChoice) noexcept HBA_NONBLOCKING {
    const int idx = std::clamp(cycleChoice, 0, static_cast<int>(choices::cycleBeats.size()) - 1);
    return choices::cycleBeats[static_cast<std::size_t>(idx)];
}

// Shared ballistic dynamics gain contour across phrase progress u in [0..1]:
// negative values emulate exponential bouncing-ball energy decay; positive values build a crescendo into Beat 1.
inline double ballisticDynamicsGain(double u, double dynamics) noexcept HBA_NONBLOCKING {
    const double t = std::clamp(u, 0.0, 1.0);
    const double d = std::clamp(dynamics, -1.0, 1.0);
    if (std::abs(d) < 1.0e-4)
        return 1.0;
    if (d > 0.0) {
        const double gStart = 1.0 - 0.78 * d;
        const double gEnd = 1.0 + 0.18 * d;
        return gStart + (gEnd - gStart) * std::pow(t, 1.35);
    }
    const double decay = -d;
    const double gStart = 1.0 + 0.14 * decay;
    return gStart * std::exp(-2.6 * decay * t);
}

std::optional<ParamId> findParam(std::string_view key) noexcept;
std::string formatValue(const ParamSpec& s, float value);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

struct Params {
    std::array<float, kParamCount> values{};

    static constexpr Params defaults() noexcept {
        Params p{};
        for (std::size_t i = 0; i < kParams.size(); ++i)
            p.values[i] = kParams[i].def;
        return p;
    }

    constexpr float& operator[](ParamId id) noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept HBA_NONBLOCKING {
        return values[static_cast<std::size_t>(id)];
    }
    constexpr bool flag(ParamId id) const noexcept HBA_NONBLOCKING { return (*this)[id] >= 0.5f; }
    constexpr bool on(ParamId id) const noexcept HBA_NONBLOCKING { return flag(id); }
    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), static_cast<int>(s.min), static_cast<int>(s.max));
    }

    hba::dsp::BallisticParams ballisticParams(double bpm,
                                              double targetNoteOverride = -1.0) const noexcept HBA_NONBLOCKING {
        hba::dsp::BallisticParams bp{};
        bp.shape = static_cast<Shape>(choice(ParamId::shape));
        bp.startHz = resolvedStartHz(choice(ParamId::startRate), static_cast<double>((*this)[ParamId::startHz]), bpm);
        const double note =
            targetNoteOverride >= 0.0 ? targetNoteOverride : static_cast<double>((*this)[ParamId::targetNote]);
        bp.targetHz = resolvedTargetHz(note, static_cast<double>((*this)[ParamId::fineTune]));
        bp.curve = static_cast<double>((*this)[ParamId::curve]);
        bp.apex = static_cast<double>((*this)[ParamId::apex]);
        return bp;
    }

    friend bool operator==(const Params&, const Params&) = default;
};

// The tempo phrases play at: the host's while it rolls, the internal one otherwise.
inline double playedBpm(const Params& p, bool playing, double hostBpm) noexcept HBA_NONBLOCKING {
    return playing && hostBpm >= kMinBpm && hostBpm <= kMaxBpm ? hostBpm : static_cast<double>(p[ParamId::internalBpm]);
}

} // namespace rc
