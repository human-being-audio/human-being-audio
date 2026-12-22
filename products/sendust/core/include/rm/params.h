// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Single source of truth for Sendust's parameters, choices, ranges, and value formatting.
// Host parameters 0..7 are always Macro 1..8; featured parameters come first (56, seven banks of eight).
#pragma once

#include <hba/core/automation.h>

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

namespace rm {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kHeadCount = 4;
inline constexpr int kFeaturedCount = 56; // 7x8 featured parameters

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

inline constexpr double kFollowerTimeConstants = 2.302585092994046; // ln(10) -> 90% settling

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Section : std::uint8_t { macros, tape, heads, dub, tone, output, motion, space };

enum class TapeFormulation : std::uint8_t { ferric = 0, chrome = 1, metal = 2, worn = 3 };
enum class TapeSpeed : std::uint8_t { ips375 = 0, ips75 = 1, ips15 = 2, ips30 = 3 };
enum class HeadPattern : std::uint8_t { quarter = 0, dotted = 1, triplet = 2, golden = 3, cascade = 4, wide = 5 };
enum class DubRouting : std::uint8_t { single = 0, pingPong = 1, multiTap = 2, kronecker = 3 };
enum class MidiMode : std::uint8_t { off = 0, sendThrow = 1, freeze = 2, choke = 3, brake = 4, kick = 5, reverse = 6 };
enum class EnvSource : std::uint8_t { input = 0, sidechain = 1 };

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 4> formulation{"Ferric", "Chrome", "Metal", "Worn"};
inline constexpr std::array<std::string_view, 4> speed{"3.75 IPS", "7.5 IPS", "15 IPS", "30 IPS"};
inline constexpr std::array<std::string_view, 6> headPattern{"1/4", "Dotted", "Triplet", "Golden", "Cascade", "Wide"};
inline constexpr std::array<std::string_view, 12> headBeats{"1/32", "1/16T", "1/16", "1/16.", "1/8T", "1/8",
                                                            "1/8.", "1/4T",  "1/4",  "1/4.",  "1/2",  "1 Bar"};
inline constexpr std::array<double, 12> headBeatQuarters{0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5,
                                                         0.75,  2.0 / 3.0, 1.0,  1.5,   2.0,       4.0};
inline constexpr std::array<std::string_view, 4> routing{"Single", "Ping-Pong", "Multi-Tap", "Kronecker"};
inline constexpr std::array<std::string_view, 7> midiMode{"Off",   "Send Throw",  "Freeze", "Choke",
                                                          "Brake", "Spring Kick", "Reverse"};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};
inline constexpr std::array<std::string_view, 3> quality{"1x", "2x", "4x"};

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{"Sine",  "Triangle", "Ramp Up", "Ramp Down", "Square",
                                                          "Steps", "Custom",   "Drift",   "ADSR"};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<int, 3> kQualityFactors{1, 2, 4};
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

    // Bank 1 (8..15): Tape Physics (Jiles-Atherton WDF + Transport)
    formulation,
    speed,
    drive,
    bias,
    headBump,
    gapLoss,
    wow,
    flutter,

    // Bank 2 (16..23): 4-Head Echo Matrix
    head1Time,
    headPattern,
    headSync,
    headBeats,
    head1Level,
    head2Level,
    head3Level,
    head4Level,

    // Bank 3 (24..31): Dub Loop & Routing
    routing,
    feedback,
    crossFeed,
    dubCutoff,
    dubRes,
    dubHpf,
    sendThrow,
    freeze,

    // Bank 4 (32..39): Tone, Sub Anchor & Output
    subAnchor,
    tilt,
    width,
    wear,
    duck,
    shield,
    mix,
    outputGain,

    // Bank 5 (40..47): Motion, Tape Bus & Brake
    motion,
    envSens,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,
    tapeInDry,
    brake,

    // Bank 6 (48..55): Varispeed, loop pitch, reverse and the spring
    varispeed,
    shift,
    reverse,
    smear,
    spring,
    springDecay,
    kick,
    dubThrow,

    // Setup parameters (non-featured, >= 56)
    midiMode,
    subLock,
    envSource,
    envAttack,
    envRelease,
    inputGain,
    limit,
    ceiling,
    glide,
    mixLock,
    inertia,
    quality,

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
static_assert(static_cast<int>(ParamId::formulation) == 8 && static_cast<int>(ParamId::head1Time) == 16);
static_assert(static_cast<int>(ParamId::routing) == 24 && static_cast<int>(ParamId::subAnchor) == 32);
static_assert(static_cast<int>(ParamId::motion) == 40 && static_cast<int>(ParamId::varispeed) == 48);
static_assert(static_cast<int>(ParamId::midiMode) == kFeaturedCount);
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

constexpr ParamId headLevelParam(int head) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::head1Level) + std::clamp(head, 0, kHeadCount - 1));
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
inline constexpr hba::core::LaneDesign kLaneDesign{.words = hba::core::kLaneKeySuffixes};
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

    // Bank 1 (8..15): Tape Physics
    mutates(makeChoice(ParamId::formulation, "formulation", "Formulation", Section::tape, choices::formulation, 0),
            0.25f),
    mutates(makeChoice(ParamId::speed, "speed", "Tape Speed", Section::tape, choices::speed, 2), 0.20f),
    mutates(makeCont(ParamId::drive, "drive", "Tape Drive", Section::tape, 0.0f, 1.0f, 0.38f, Unit::percent), 0.25f),
    mutates(makeCont(ParamId::bias, "bias", "Tape Bias", Section::tape, -1.0f, 1.0f, 0.0f, Unit::percent), 0.35f),
    mutates(makeCont(ParamId::headBump, "headBump", "Head Bump", Section::tape, 0.0f, 1.0f, 0.32f, Unit::percent),
            0.30f),
    mutates(makeCont(ParamId::gapLoss, "gapLoss", "Gap Loss", Section::tape, 0.0f, 1.0f, 0.24f, Unit::percent), 0.30f),
    mutates(makeCont(ParamId::wow, "wow", "Wow", Section::tape, 0.0f, 1.0f, 0.18f, Unit::percent), 0.30f),
    mutates(makeCont(ParamId::flutter, "flutter", "Flutter", Section::tape, 0.0f, 1.0f, 0.12f, Unit::percent), 0.30f),

    // Bank 2 (16..23): 4-Head Echo Matrix
    mutates(
        makeCont(ParamId::head1Time, "head1Time", "Tap Time", Section::heads, 20.0f, 2000.0f, 250.0f, Unit::ms, 0.0f),
        0.25f),
    mutates(makeChoice(ParamId::headPattern, "headPattern", "Head Pattern", Section::heads, choices::headPattern, 1),
            0.25f),
    makeToggle(ParamId::headSync, "headSync", "Tempo Sync", Section::heads, true),
    makeChoice(ParamId::headBeats, "headBeats", "Tap Division", Section::heads, choices::headBeats, 6),
    mutates(
        makeCont(ParamId::head1Level, "head1Level", "Head 1 Level", Section::heads, 0.0f, 1.0f, 0.85f, Unit::percent),
        0.25f),
    mutates(
        makeCont(ParamId::head2Level, "head2Level", "Head 2 Level", Section::heads, 0.0f, 1.0f, 0.65f, Unit::percent),
        0.30f),
    mutates(
        makeCont(ParamId::head3Level, "head3Level", "Head 3 Level", Section::heads, 0.0f, 1.0f, 0.45f, Unit::percent),
        0.30f),
    mutates(
        makeCont(ParamId::head4Level, "head4Level", "Head 4 Level", Section::heads, 0.0f, 1.0f, 0.30f, Unit::percent),
        0.30f),

    // Bank 3 (24..31): Dub Loop & Routing
    mutates(makeChoice(ParamId::routing, "routing", "Dub Routing", Section::dub, choices::routing, 1), 0.20f),
    mutates(makeCont(ParamId::feedback, "feedback", "Feedback", Section::dub, 0.0f, 1.15f, 0.48f, Unit::percent),
            0.20f),
    mutates(makeCont(ParamId::crossFeed, "crossFeed", "Cross-Feed", Section::dub, 0.0f, 1.0f, 0.35f, Unit::percent),
            0.30f),
    mutates(makeCont(ParamId::dubCutoff, "dubCutoff", "Dub Cutoff", Section::dub, 120.0f, 16000.0f, 4200.0f, Unit::hz,
                     0.0f),
            0.25f),
    mutates(makeCont(ParamId::dubRes, "dubRes", "Dub Resonance", Section::dub, 0.0f, 0.90f, 0.18f, Unit::percent),
            0.25f),
    mutates(makeCont(ParamId::dubHpf, "dubHpf", "Loop HPF", Section::dub, 20.0f, 1200.0f, 140.0f, Unit::hz, 0.0f),
            0.20f),
    makeToggle(ParamId::sendThrow, "sendThrow", "Send Throw", Section::dub, false),
    makeToggle(ParamId::freeze, "freeze", "Sound-on-Sound", Section::dub, false),

    // Bank 4 (32..39): Tone, Sub Anchor & Output
    makeCont(ParamId::subAnchor, "subAnchor", "Sub Anchor", Section::tone, 40.0f, 320.0f, 110.0f, Unit::hz, 0.0f),
    mutates(makeCont(ParamId::tilt, "tilt", "Tilt", Section::tone, -12.0f, 12.0f, 0.0f, Unit::dB), 0.25f),
    mutates(makeCont(ParamId::width, "width", "Width", Section::tone, 0.0f, 2.0f, 1.15f, Unit::percent), 0.25f),
    mutates(makeCont(ParamId::wear, "wear", "Tape Wear", Section::tone, 0.0f, 1.0f, 0.15f, Unit::percent), 0.30f),
    mutates(makeCont(ParamId::duck, "duck", "Duck", Section::output, 0.0f, 1.0f, 0.20f, Unit::percent), 0.25f),
    mutates(makeCont(ParamId::shield, "shield", "Transient Shield", Section::output, 0.0f, 1.0f, 0.25f, Unit::percent),
            0.25f),
    makeCont(ParamId::mix, "mix", "Mix", Section::output, 0.0f, 1.0f, 0.36f, Unit::percent),
    makeCont(ParamId::outputGain, "outputGain", "Output", Section::output, -18.0f, 12.0f, 0.0f, Unit::dB),

    // Bank 5 (40..47): Motion, Tape Bus & Brake
    mutates(makeCont(ParamId::motion, "motion", "Motion", Section::motion, 0.0f, 1.0f, 1.0f, Unit::percent), 0.25f),
    makeCont(ParamId::envSens, "envSens", "Env Sensitivity", Section::output, -24.0f, 24.0f, 0.0f, Unit::dB),
    makeCont(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed", Section::motion,
             static_cast<float>(hba::dsp::kLaneSpeedMin), static_cast<float>(hba::dsp::kLaneSpeedMax), 1.0f,
             Unit::ratio, 0.0f),
    makeCont(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed", Section::motion,
             static_cast<float>(hba::dsp::kLaneSpeedMin), static_cast<float>(hba::dsp::kLaneSpeedMax), 1.0f,
             Unit::ratio, 0.0f),
    makeCont(ParamId::mod3Speed, "mod3Speed", "Mod 3 Speed", Section::motion,
             static_cast<float>(hba::dsp::kLaneSpeedMin), static_cast<float>(hba::dsp::kLaneSpeedMax), 1.0f,
             Unit::ratio, 0.0f),
    makeCont(ParamId::mod4Speed, "mod4Speed", "Mod 4 Speed", Section::motion,
             static_cast<float>(hba::dsp::kLaneSpeedMin), static_cast<float>(hba::dsp::kLaneSpeedMax), 1.0f,
             Unit::ratio, 0.0f),
    makeToggle(ParamId::tapeInDry, "tapeInDry", "Tape Bus", Section::tape, false),
    makeToggle(ParamId::brake, "brake", "Tape Brake", Section::dub, false),

    // Bank 6 (48..55): Varispeed, loop pitch, reverse and the spring
    mutates(
        makeCont(ParamId::varispeed, "varispeed", "Varispeed", Section::heads, -12.0f, 12.0f, 0.0f, Unit::semitones),
        0.15f),
    mutates(makeCont(ParamId::shift, "shift", "Loop Shift", Section::dub, -12.0f, 12.0f, 0.0f, Unit::semitones), 0.15f),
    makeToggle(ParamId::reverse, "reverse", "Reverse", Section::heads, false),
    // Both rest at 0 in most patches: a full route takes them all the way in.
    mutates(makeCont(ParamId::smear, "smear", "Smear", Section::space, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
                     ModScale::automatic, 1.0f),
            0.30f),
    mutates(makeCont(ParamId::spring, "spring", "Spring", Section::space, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
                     ModScale::automatic, 1.0f),
            0.25f),
    mutates(makeCont(ParamId::springDecay, "springDecay", "Spring Decay", Section::space, 300.0f, 8000.0f, 2200.0f,
                     Unit::ms, 0.0f),
            0.25f),
    makeToggle(ParamId::kick, "kick", "Spring Kick", Section::space, false),
    makeToggle(ParamId::dubThrow, "dubThrow", "Throw", Section::dub, false),

    // Setup parameters
    makeChoice(ParamId::midiMode, "midiMode", "MIDI Door", Section::dub, choices::midiMode, 0, false),
    makeToggle(ParamId::subLock, "subLock", "Sub Anchor Lock", Section::tone, true, false),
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
    makeCont(ParamId::glide, "glide", "Key Glide", Section::output, 0.0f, 500.0f, 20.0f, Unit::ms, 2.0f, false,
             ModScale::none),
    makeToggle(ParamId::mixLock, "mixLock", "Mix Lock", Section::output, false, false),
    makeCont(ParamId::inertia, "inertia", "Motor Inertia", Section::heads, 10.0f, 2000.0f, 220.0f, Unit::ms, 0.0f,
             false, ModScale::none),
    makeChoice(ParamId::quality, "quality", "Quality", Section::output, choices::quality, 1, false),
};
} // namespace detail

inline constexpr auto kParams =
    hba::core::hostTable(hba::core::joinRows(std::to_array(detail::kFixedRows),
                                             // Motion modulators
                                             detail::lane(0, {.on = 1.0f, .rate = 2, .hz = 1.0f}),
                                             detail::lane(1, {.on = 1.0f, .rate = 2, .hz = 1.0f}),
                                             detail::lane(2, {.on = 1.0f, .rate = 2, .hz = 1.0f}),
                                             detail::lane(3, {.on = 1.0f, .rate = 2, .hz = 1.0f})),
                         {"midiMode", "mixLock", "quality"});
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
static_assert(kFeaturedCount % 8 == 0, "featured parameters fill whole banks of eight");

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
    const bool note =
        s.unit == Unit::hz && (s.id == ParamId::dubCutoff || s.id == ParamId::dubHpf || s.id == ParamId::subAnchor);
    return {s.unit, sign, note};
}

std::optional<ParamId> findParam(std::string_view key) noexcept;
std::string_view sectionName(Section section) noexcept;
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

    friend bool operator==(const Params&, const Params&) = default;
};

} // namespace rm
