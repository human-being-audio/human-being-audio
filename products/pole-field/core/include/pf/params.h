// SPDX-License-Identifier: AGPL-3.0-or-later
// The parameter table. The engine's Params, the plugin's host parameters, the editor's labels, the preset files
// and the modulation destinations all derive from it, so a parameter is defined exactly once.
//
// Conventions (the studio kit's): a "%" value is stored 0..1 (or -1..1) and shown x100; `skew` maps the
// normalised position as real = min + span * norm^skew, 0 meaning logarithmic; frequencies and times that span
// decades are logarithmic; phases are degrees and wrap. Every continuous parameter is a modulation destination
// unless its `mod` says none, with its scale and reach; the engine reads every destination once per 8-sample
// control tick (ModTiming::block).
//
// Host order: the eight macros are parameters 0..7 (Push and Live's device bank map a plug-in's first eight to
// their first bank), then four more whole banks of eight automatable parameters (40 in all: Live shows an empty
// device panel above 64), then the setup choices and the four Motion modulators' settings, which hosts cannot
// automate (a macro or a route moves them).
#pragma once

#include "pf/nonblocking.h"

#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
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

namespace pf {

inline constexpr int kMacroCount = 8;
// The Motion modulators (Mod 1..4).
inline constexpr int kModCount = 4;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

// Where a parameter lives: the editor's pages and the matrix's destination groups.
enum class Section : std::uint8_t { macro, morph, filter, drive, fm, sub, follow, output, motion, setup };

enum class ParamId : std::uint8_t {
    // Bank 1 (0..7): the eight macros.
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 2 (8..15): the morph and the filter.
    morphX,
    morphY,
    morphZ,
    freq,
    res,
    transform,
    spread,
    mix,

    // Bank 3 (16..23): the cube and the drive.
    cube,
    topology,
    stages,
    stereoMode,
    drive,
    asym,
    foldType,
    drivePos,

    // Bank 4 (24..31): FM, the sub lock and the output.
    fmAmount,
    subLock,
    subSplit,
    fit,
    inputGain,
    outputGain,
    limit,
    ceiling,

    // Bank 5 (32..39): Motion, the follower and the modulators' speeds (performance controls).
    motion,
    envSens,
    envAttack,
    envRelease,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    // Setup (not automatable).
    quality,
    glide,
    fmSource,
    envSource,

    // The four Motion modulators: musical lengths, feel, stepped Speed, swing, shapes and envelopes.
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
// The parameters a host may automate: the first 40, in five banks of eight.
inline constexpr int kAutomatableCount = 40;

// A Motion modulator's settings, in the order their parameters follow modNOn (Speed sits in the automatable bank
// 5, so a host can perform it).
enum class ModField : std::uint8_t {
    on,
    rate, // the length (a note value)
    phase,
    depth,
    shape,
    follow,
    ratio,
    mode,
    hz, // the rate in the free modes
    sustain,
    loop,
    feel,
    speed,
    swing
};
inline constexpr int kModFieldCount = 14;
inline constexpr int kModParamStride = 13; // the fields stored after modNOn (all but speed)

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

struct ParamSpec {
    ParamId id{};
    std::string_view key;
    std::string_view name;
    ParamKind kind = ParamKind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    Unit unit = Unit::none;
    // real = min + (max - min) * normalised^skew. Zero means logarithmic.
    float skew = 1.0f;
    std::span<const std::string_view> choices{};
    bool automatable = true;
    // How a route moves it (automatic: octaves on a log scale, wrapping in degrees, else linear; a choice or
    // toggle is never a destination) and how far at full depth (0: two octaves on a log scale, else half the
    // range). Every destination is read once per control tick.
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    Section section = Section::filter;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 12> cube{"Neuro Chew",   "Vocal Matrix",  "Phase Razor",  "Metal Reactor",
                                                       "Break Sculpt", "Acid Ladder",   "Subterranean", "Flange Jaw",
                                                       "Brass & Reed", "Acoustic Body", "Liquid Choir", "Imprint Cube"};
inline constexpr std::array<std::string_view, 3> topology{"Serial", "Hybrid", "Parallel"};
inline constexpr std::array<std::string_view, 4> stages{"4P", "8P", "12P", "14P"};
inline constexpr std::array<std::string_view, 3> stereoMode{"Stereo", "Mid", "Side"};
inline constexpr std::array<std::string_view, 3> fmSource{"Input", "Sidechain", "Pitch Sine"};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};
inline constexpr std::array<std::string_view, 11> foldType{
    "Tube",     "Clip",     "Fold",         "Buchla",    "Sine",        "Parabolic",
    "Asym 7:1", "Asym 4:1", "Digital Wrap", "Rectifier", "Soft Bounce",
};
// Where the drive sits: before the sections, between them (two shapers inside the cascade) or after them.
inline constexpr std::array<std::string_view, 3> drivePos{"Before", "Between", "After"};
// The oversampling factor the filterbank and the drive run at.
inline constexpr std::array<std::string_view, 3> quality{"2\xc3\x97", "4\xc3\x97", "8\xc3\x97"};

// The Motion modulators' choices (the shared lane vocabulary, as Lineage and Torus Glide show it).
inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<int, 4> kStageCounts{2, 4, 6, 7};
inline constexpr std::array<int, 3> kQualityFactors{2, 4, 8};
// Quarter notes per Motion cycle for each length choice (32 bars .. 1/32).
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

enum class Topology : std::uint8_t { serial, hybrid, parallel };
enum class StereoMode : std::uint8_t { stereo, mid, side };
enum class FmSource : std::uint8_t { input, sidechain, pitchSine };
enum class EnvSource : std::uint8_t { input, sidechain };
enum class FoldType : std::uint8_t {
    tube,
    clip,
    fold,
    buchla,
    sine,
    parabolic,
    asymSoft,
    asymTube,
    wrap,
    rectifier,
    bounce
};
enum class DrivePos : std::uint8_t { pre, inter, post };
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

// The follower's and the glide's times are the time to go 90% of the way: ln 10 one-pole time constants.
inline constexpr double kFollowerTimeConstants = 2.302585092994046;

// Freq's reach: a full-depth route moves it 96 semitones, so the Key and Bend sources (the played note and the
// bend in semitones over 96) track exactly at +100%, and what the routes play may go past the set range (+-48) to
// +-96: the note tracks across the keyboard as it always did (the cube's sections hold to 30 Hz..18.5 kHz).
inline constexpr float kFreqReach = 96.0f;
inline constexpr float kFreqPlayedLimit = 96.0f;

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
                           std::span<const std::string_view> list, int def, Section section, bool automatable = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::choice,
            .max = static_cast<float>(list.size() - 1),
            .def = static_cast<float>(def),
            .choices = list,
            .automatable = automatable,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec toggle(ParamId id, std::string_view key, std::string_view name, bool def, Section section,
                           bool automatable = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = choices::offOn,
            .automatable = automatable,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec setup(ParamSpec s) {
    s.automatable = false;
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
    // Read in kLaneSpeeds' steps (hba::dsp::laneSpeedStep), so a swept speed stays on the bar.
    return ranged(id, key, name, hba::dsp::kLaneSpeedMin, hba::dsp::kLaneSpeedMax, 1.0f, Unit::ratio, 0.0f,
                  Section::motion, 2.0f);
}
} // namespace detail

#define PF_MOD_SPECS(N, ON, RATE, PHASE)                                                                               \
    detail::setup(detail::toggle(ParamId::mod##N##On, "mod" #N "On", "Mod " #N " On", ON, Section::motion)),           \
        detail::setup(detail::choice(ParamId::mod##N##Rate, "mod" #N "Rate", "Mod " #N " Length", choices::modRate,    \
                                     RATE, Section::motion)),                                                          \
        detail::setup(detail::ranged(ParamId::mod##N##Phase, "mod" #N "Phase", "Mod " #N " Phase", 0.0f, 360.0f,       \
                                     PHASE, Unit::degrees, 1.0f, Section::motion, 180.0f)),                            \
        detail::setup(detail::amount(ParamId::mod##N##Depth, "mod" #N "Depth", "Mod " #N " Depth", 1.0f,               \
                                     Section::motion, 1.0f)),                                                          \
        detail::setup(detail::choice(ParamId::mod##N##Shape, "mod" #N "Shape", "Mod " #N " Shape", choices::modShape,  \
                                     0, Section::motion)),                                                             \
        detail::setup(detail::choice(ParamId::mod##N##Follow, "mod" #N "Follow", "Mod " #N " Follow",                  \
                                     choices::modFollow, 0, Section::motion)),                                         \
        detail::setup(detail::choice(ParamId::mod##N##Ratio, "mod" #N "Ratio", "Mod " #N " Ratio", choices::modRatio,  \
                                     3, Section::motion)),                                                             \
        detail::setup(detail::choice(ParamId::mod##N##Mode, "mod" #N "Mode", "Mod " #N " Mode", choices::modMode, 0,   \
                                     Section::motion)),                                                                \
        detail::setup(detail::ranged(ParamId::mod##N##Hz, "mod" #N "Hz", "Mod " #N " Rate", hba::dsp::kLaneMinHz,      \
                                     hba::dsp::kLaneMaxHz, hba::dsp::kLaneDefaultHz, Unit::hz, 0.0f, Section::motion,  \
                                     2.0f)),                                                                           \
        detail::setup(detail::amount(ParamId::mod##N##Sustain, "mod" #N "Sustain", "Mod " #N " Sustain", 1.0f,         \
                                     Section::motion, 0.5f)),                                                          \
        detail::setup(                                                                                                 \
            detail::toggle(ParamId::mod##N##Loop, "mod" #N "Loop", "Mod " #N " Loop", false, Section::motion)),        \
        detail::setup(detail::choice(ParamId::mod##N##Feel, "mod" #N "Feel", "Mod " #N " Feel", choices::modFeel, 0,   \
                                     Section::motion)),                                                                \
        detail::setup(detail::ranged(ParamId::mod##N##Swing, "mod" #N "Swing", "Mod " #N " Swing",                     \
                                     hba::dsp::kLaneSwingMin, hba::dsp::kLaneSwingMax, 0.5f, Unit::percent, 1.0f,      \
                                     Section::motion, 0.25f))

namespace detail {
// Order must match ParamId (checked below).
constexpr std::array<ParamSpec, kParamCount> makeParamTable() {
    using P = ParamId;
    using S = Section;
    return {{
        detail::macro(P::macro1, "macro1", "Macro 1"),
        detail::macro(P::macro2, "macro2", "Macro 2"),
        detail::macro(P::macro3, "macro3", "Macro 3"),
        detail::macro(P::macro4, "macro4", "Macro 4"),
        detail::macro(P::macro5, "macro5", "Macro 5"),
        detail::macro(P::macro6, "macro6", "Macro 6"),
        detail::macro(P::macro7, "macro7", "Macro 7"),
        detail::macro(P::macro8, "macro8", "Macro 8"),

        // The morph through the cube's eight corners (log-frequency and log-Q interpolation, pf/cubes.h).
        detail::amount(P::morphX, "morphX", "Morph X", 0.36f, S::morph),
        detail::amount(P::morphY, "morphY", "Morph Y", 0.28f, S::morph),
        detail::amount(P::morphZ, "morphZ", "Morph Z", 0.18f, S::morph),
        // Every pole and zero shifted together, in semitones (F1 = 0 when the Key route tracks the played note).
        detail::ranged(P::freq, "freq", "Freq", -48.0f, 48.0f, 0.0f, Unit::semitones, 1.0f, S::filter, kFreqReach),
        detail::amount(P::res, "res", "Resonance", 0.62f, S::filter),
        // Each zero's distance from its pole, bent (the dipoles' tilt).
        detail::bipolar(P::transform, "transform", "Transform", 0.0f, S::filter),
        // Even sections shifted up and odd ones down in the left channel, the other way in the right (5 st at 100%).
        detail::amount(P::spread, "spread", "Spread", 0.22f, S::filter),
        detail::amount(P::mix, "mix", "Mix", 1.0f, S::output),

        detail::choice(P::cube, "cube", "Cube", choices::cube, 0, S::filter),
        detail::choice(P::topology, "topology", "Topology", choices::topology, 0, S::filter),
        detail::choice(P::stages, "stages", "Poles", choices::stages, 3, S::filter),
        detail::choice(P::stereoMode, "stereoMode", "Routing", choices::stereoMode, 0, S::filter),
        detail::amount(P::drive, "drive", "Drive", 0.34f, S::drive),
        detail::amount(P::asym, "asym", "Asym", 0.14f, S::drive),
        detail::choice(P::foldType, "foldType", "Shaper", choices::foldType, 0, S::drive),
        detail::choice(P::drivePos, "drivePos", "Drive At", choices::drivePos, 1, S::drive),

        // Audio-rate FM of every section's frequency (+-2.2 octaves of the FM signal at 100%).
        detail::amount(P::fmAmount, "fmAmount", "FM", 0.0f, S::fm, 1.0f),
        detail::toggle(P::subLock, "subLock", "Sub Lock", true, S::sub),
        // The LR4 crossover under which the sub stays mono and out of the filterbank, one octave a full route.
        detail::ranged(P::subSplit, "subSplit", "Sub Split", 40.0f, 250.0f, 110.0f, Unit::hz, 0.0f, S::sub, 1.0f),
        // The sub's phase against the filtered body, turned by a Hilbert rotator (accurate 20..400 Hz).
        detail::ranged(P::fit, "fit", "Fit", 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f, S::sub),
        detail::ranged(P::inputGain, "inputGain", "Input", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::outputGain, "outputGain", "Output", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::toggle(P::limit, "limit", "Limit", true, S::output),
        // The limiter's sample-peak ceiling.
        detail::ranged(P::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, Unit::dB, 1.0f, S::output),

        // How far the four Motion modulators move what they are routed to (their sends, scaled together).
        detail::amount(P::motion, "motion", "Motion", 0.55f, S::motion),
        // The envelope follower (the Env source): what it hears, and the times it takes to rise and to fall 90% of
        // the way to a new level (a one-pole each way, kFollowerTimeConstants time constants).
        detail::ranged(P::envSens, "envSens", "Env Sens", -12.0f, 24.0f, 6.0f, Unit::dB, 1.0f, S::follow, 12.0f),
        detail::ranged(P::envAttack, "envAttack", "Env Attack", 1.0f, 250.0f, 18.42f, Unit::ms, 0.0f, S::follow),
        detail::ranged(P::envRelease, "envRelease", "Env Release", 10.0f, 2000.0f, 322.4f, Unit::ms, 0.0f, S::follow),
        detail::modSpeed(P::mod1Speed, "mod1Speed", "Mod 1 Speed"),
        detail::modSpeed(P::mod2Speed, "mod2Speed", "Mod 2 Speed"),
        detail::modSpeed(P::mod3Speed, "mod3Speed", "Mod 3 Speed"),
        detail::modSpeed(P::mod4Speed, "mod4Speed", "Mod 4 Speed"),

        detail::setup(detail::choice(P::quality, "quality", "Quality", choices::quality, 1, S::setup)),
        // The Key source's glide: the time a new note takes to come 90% of the way (a one-pole on the note).
        detail::setup(detail::unrouted(
            detail::ranged(P::glide, "glide", "Glide", 0.0f, 700.0f, 41.45f, Unit::ms, 3.0f, S::setup))),
        detail::setup(detail::choice(P::fmSource, "fmSource", "FM Source", choices::fmSource, 0, S::fm)),
        detail::setup(detail::choice(P::envSource, "envSource", "Env Source", choices::envSource, 0, S::follow)),

        // Mod 1 and 2 start moving the morph as Pole Field always has (a half note and a bar, a quarter cycle
        // apart); Mod 3 and 4 off.
        PF_MOD_SPECS(1, true, 6, 0.0f),
        PF_MOD_SPECS(2, true, 5, 90.0f),
        PF_MOD_SPECS(3, false, 7, 180.0f),
        PF_MOD_SPECS(4, false, 8, 270.0f),
    }};
}
} // namespace detail

#undef PF_MOD_SPECS

inline constexpr std::array<ParamSpec, kParamCount> kParams = detail::makeParamTable();

constexpr const ParamSpec& spec(ParamId id) noexcept {
    return kParams[std::min(static_cast<std::size_t>(id), static_cast<std::size_t>(kParamCount) - 1)];
}

// The table is checked at compile time: a bad entry fails the build.
namespace detail {
constexpr int automatableCount() {
    int n = 0;
    for (const auto& s : kParams)
        n += s.automatable ? 1 : 0;
    return n;
}
constexpr bool automatableComeFirst() {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (kParams[i].automatable != (i < static_cast<std::size_t>(kAutomatableCount)))
            return false;
    return true;
}
constexpr bool tableIsValid() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& s = kParams[i];
        if (static_cast<std::size_t>(s.id) != i || s.key.empty() || s.name.empty())
            return false;
        if (!(s.min < s.max) || s.def < s.min || s.def > s.max || s.skew < 0.0f)
            return false;
        if (s.skew == 0.0f && s.min <= 0.0f)
            return false;
        if (s.kind != ParamKind::continuous && s.choices.size() != static_cast<std::size_t>(s.max) + 1)
            return false;
        if (s.kind == ParamKind::continuous && s.unit == Unit::none)
            return false; // every continuous value says what it is
        for (std::size_t j = 0; j < i; ++j)
            if (kParams[j].key == s.key || kParams[j].name == s.name)
                return false;
    }
    return true;
}
constexpr bool modParamsMatch() {
    for (int m = 0; m < kModCount; ++m) {
        const std::string_view n = m == 0 ? "1" : m == 1 ? "2" : m == 2 ? "3" : "4";
        constexpr std::array<std::string_view, kModFieldCount> kFields{"On",     "Rate",  "Phase", "Depth", "Shape",
                                                                       "Follow", "Ratio", "Mode",  "Hz",    "Sustain",
                                                                       "Loop",   "Feel",  "Speed", "Swing"};
        for (int f = 0; f < kModFieldCount; ++f) {
            const auto key = spec(modParam(m, static_cast<ModField>(f))).key;
            if (key.size() != 4 + kFields[static_cast<std::size_t>(f)].size() || key.substr(0, 3) != "mod" ||
                key.substr(3, 1) != n || key.substr(4) != kFields[static_cast<std::size_t>(f)])
                return false;
        }
    }
    return true;
}
} // namespace detail
static_assert(detail::tableIsValid(), "parameter table is inconsistent (order, ranges, units, unique keys and names)");
// Ableton Live opens a plug-in with more than 64 automatable parameters to an empty device panel.
static_assert(detail::automatableCount() == kAutomatableCount && kAutomatableCount <= 64 && kAutomatableCount % 8 == 0,
              "at most 64 automatable parameters, in whole banks of eight");
static_assert(detail::automatableComeFirst(), "the automatable parameters come first, the setup after them");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7 &&
                  spec(ParamId::macro8).key == "macro8" && spec(macroParam(3)).key == "macro4",
              "the eight macros are the first eight parameters");
static_assert(detail::modParamsMatch(), "modParam(mod, field) names the field's parameter");
static_assert(spec(ParamId::quality).choices.size() == kQualityFactors.size());
static_assert(spec(ParamId::stages).choices.size() == kStageCounts.size());
static_assert(choices::modShape.size() == static_cast<std::size_t>(hba::dsp::LaneWaveform::adsr) + 1);

inline float clampValue(const ParamSpec& s, float v) noexcept PF_NONBLOCKING {
    return hba::core::clampParam(v, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}
inline float toNormalised(const ParamSpec& s, float real) noexcept PF_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}
inline float fromNormalised(const ParamSpec& s, float norm) noexcept PF_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}
// Kept for callers written before the shared names.
inline float clampToRange(const ParamSpec& s, float v) noexcept PF_NONBLOCKING { return clampValue(s, v); }

// How a parameter's value reads as text (hba/core/value_text.h): a bipolar range carries a sign; the sub split
// shows its note.
constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    return {s.unit, s.min < 0.0f, s.id == ParamId::subSplit};
}

// A Motion modulator's Speed: it plays in kLaneSpeeds' steps, so its text names the step and typing reads one.
constexpr bool isModSpeed(ParamId id) noexcept { return id >= ParamId::mod1Speed && id <= ParamId::mod4Speed; }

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

    int choice(ParamId id) const noexcept PF_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), static_cast<int>(s.min), static_cast<int>(s.max));
    }
    bool on(ParamId id) const noexcept PF_NONBLOCKING { return (*this)[id] >= 0.5f; }
    bool flag(ParamId id) const noexcept PF_NONBLOCKING { return on(id); }
    void set(ParamId id, float v) noexcept PF_NONBLOCKING { (*this)[id] = clampValue(spec(id), v); }

    bool operator==(const Params&) const = default;
};

std::optional<ParamId> findParam(std::string_view key);

// "2.40 kHz", "22%", "8.00 ms", "-0.3 dB", "90°", "×1.5", a choice's name, "On".
std::string formatValue(const ParamSpec& s, float real);
// A typed value, read the way formatValue writes it (and the shared forms: "2.4k", "0.5 s", "-3 dB", a note name
// for the sub split, a choice's name, "on"/"off"). Clamped to the range; nothing if unreadable.
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace pf
