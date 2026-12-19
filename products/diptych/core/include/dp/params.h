// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The parameter table. The engine's Params, the plugin's host parameters, the editor's labels, the preset files
// and the modulation destinations all derive from it, so a parameter is defined exactly once.
//
// Conventions (the studio kit's): a "%" value is stored 0..1 (or -1..1) and shown x100; `skew` maps the
// normalised position as real = min + span * norm^skew, 0 meaning logarithmic; frequencies and times that span
// decades are logarithmic; phases are degrees and wrap. Every continuous parameter is a modulation destination
// unless its `mod` says none, with its scale and reach; the engine reads every destination once per control
// tick (ModTiming::block).
//
// Host order: the eight macros are parameters 0..7 (Push and Live's device bank map a plug-in's first eight to
// their first bank), then a whole bank of eight for each filter (the same eight, in the same order), one for
// the circuit and the output and one for Motion and the follower (40 in all: Live shows an empty device panel
// above 64), then the setup choices and the four Motion modulators' settings, which hosts cannot automate (a
// macro or a route moves them).
#pragma once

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

namespace dp {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t { macro, filter1, filter2, circuit, follow, output, motion, setup };

enum class ParamId : std::uint8_t {
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    f1Cutoff,
    f1Res,
    f1Shape,
    f1Drive,
    f1Spread,
    f1Level,
    f1Model,
    f1On,

    f2Cutoff,
    f2Res,
    f2Shape,
    f2Drive,
    f2Spread,
    f2Level,
    f2Model,
    f2On,

    routing,
    balance,
    link,
    mix,
    inputGain,
    outputGain,
    limit,
    ceiling,

    motion,
    envSens,
    envAttack,
    envRelease,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    quality,
    glide,
    envSource,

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

    f1Instrument,
    f2Instrument,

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

inline constexpr int kFilterCount = 2;
enum class FilterField : std::uint8_t { cutoff, res, shape, drive, spread, level, model, on };
inline constexpr int kFilterFieldCount = 8;
constexpr ParamId filterParam(int filter, FilterField field) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::f1Cutoff) +
                                std::clamp(filter, 0, kFilterCount - 1) * kFilterFieldCount + static_cast<int>(field));
}

// Hosts store Model automation as index / 22. Even appending a choice would retune recorded moves.
// Instrument selects a different circuit, or Studio to follow that automated Model.
constexpr ParamId instrumentParam(int filter) noexcept {
    return filter <= 0 ? ParamId::f1Instrument : ParamId::f2Instrument;
}
inline constexpr int kInstrumentCount = 23;
inline constexpr int kModelCount = hba::dsp::kFilterModelCount - 1;
static_assert(kModelCount == 23, "Keep the recorded Model steps fixed and add new choices to Instrument");
static_assert(static_cast<int>(hba::dsp::FilterModel::thru) == kModelCount, "Thru is the catalogue's last model");
constexpr hba::dsp::FilterModel modelAt(int choice) noexcept {
    return static_cast<hba::dsp::FilterModel>(std::clamp(choice, 0, kModelCount - 1));
}
constexpr int modelChoice(hba::dsp::FilterModel model) noexcept {
    return std::clamp(static_cast<int>(model), 0, kModelCount - 1);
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
    Section section = Section::filter1;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, kModelCount> model = [] {
    std::array<std::string_view, kModelCount> names{};
    for (int i = 0; i < kModelCount; ++i)
        names[static_cast<std::size_t>(i)] = hba::dsp::filterInfo(modelAt(i)).name;
    return names;
}();
inline constexpr std::array<std::string_view, kInstrumentCount> instrument{
    "Studio",        "Sine LP 24", "Comp LP 24",     "Edge LP 24",   "Diode 18",     "Morph 12",
    "Phase Warp",    "Peak Morph", "Vocal Ah-Ee",    "Phase Shift",  "Wing Phaser",  "Swept Formant",
    "Acid 24-Notch", "Sub Scoop",  "Dual Resonator", "Flange Comb",  "Liquid LP-HP", "Metal Cavity",
    "Hollow Tube",   "Talkbox",    "Neuro Snarl",    "Warm Tape LP", "Allpass Warp"};
inline constexpr std::array<std::string_view, 4> routing{"Serial", "Parallel", "Left/Right", "Mid/Side"};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};
// The oversampling factor the filters and their drive run at.
inline constexpr std::array<std::string_view, 3> quality{"2\xc3\x97", "4\xc3\x97", "8\xc3\x97"};

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<int, 3> kQualityFactors{2, 4, 8};
// Quarter notes per Motion cycle for each length choice (32 bars .. 1/32).
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

enum class Routing : std::uint8_t { serial, parallel, leftRight, midSide };
enum class EnvSource : std::uint8_t { input, sidechain };
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

// The follower's and the glide's times are the time to go 90% of the way: ln 10 one-pole time constants.
inline constexpr double kFollowerTimeConstants = 2.302585092994046;

// The cutoffs' range, and their reach: a full-depth route moves a cutoff eight octaves (96 semitones), so the Key
// and Bend sources (the played note and the bend, in semitones over 96) track exactly at +100%.
inline constexpr float kCutoffMinHz = 20.0f;
inline constexpr float kCutoffMaxHz = 20000.0f;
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
constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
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

namespace detail {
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
} // namespace detail

#define DP_FILTER_SPECS(N, CUTOFF, RES, MODEL)                                                                         \
    detail::mutates(0.38f,                                                                                             \
                    detail::ranged(ParamId::f##N##Cutoff, "f" #N "Cutoff", "Filter " #N " Cutoff", kCutoffMinHz,       \
                                   kCutoffMaxHz, CUTOFF, Unit::hz, 0.0f, Section::filter##N, kCutoffReachOctaves)),    \
        detail::mutates(0.32f, detail::amount(ParamId::f##N##Res, "f" #N "Res", "Filter " #N " Resonance", RES,        \
                                              Section::filter##N)),                                                    \
        detail::mutates(0.38f, detail::amount(ParamId::f##N##Shape, "f" #N "Shape", "Filter " #N " Shape", 0.5f,       \
                                              Section::filter##N)),                                                    \
        detail::mutates(0.28f, detail::amount(ParamId::f##N##Drive, "f" #N "Drive", "Filter " #N " Drive", 0.0f,       \
                                              Section::filter##N, 1.0f)),                                              \
        detail::mutates(0.35f, detail::bipolar(ParamId::f##N##Spread, "f" #N "Spread", "Filter " #N " Spread", 0.0f,   \
                                               Section::filter##N)),                                                   \
        detail::mutates(0.22f, detail::ranged(ParamId::f##N##Level, "f" #N "Level", "Filter " #N " Level", -24.0f,     \
                                              12.0f, 0.0f, Unit::dB, 1.0f, Section::filter##N, 12.0f)),                \
        detail::mutates(0.25f, detail::choice(ParamId::f##N##Model, "f" #N "Model", "Filter " #N " Model",             \
                                              choices::model, modelChoice(MODEL), Section::filter##N)),                \
        detail::toggle(ParamId::f##N##On, "f" #N "On", "Filter " #N " On", true, Section::filter##N)

namespace detail {
constexpr std::array<ParamSpec, kParamCount> makeParamTable() {
    using P = ParamId;
    using S = Section;
    constexpr ParamSpec fixed[]{
        detail::macro(P::macro1, "macro1", "Macro 1"),
        detail::macro(P::macro2, "macro2", "Macro 2"),
        detail::macro(P::macro3, "macro3", "Macro 3"),
        detail::macro(P::macro4, "macro4", "Macro 4"),
        detail::macro(P::macro5, "macro5", "Macro 5"),
        detail::macro(P::macro6, "macro6", "Macro 6"),
        detail::macro(P::macro7, "macro7", "Macro 7"),
        detail::macro(P::macro8, "macro8", "Macro 8"),

        // Filter 1 and Filter 2: a model from the studio's catalogue, its cutoff, resonance and shape (Morph's
        // place between low-pass and high-pass, the Vari models' slope: FilterInfo::shape), the drive into it, how
        // far apart it sits in the left and the right channel, its level, and whether it is in the circuit.
        DP_FILTER_SPECS(1, 1200.0f, 0.3f, hba::dsp::FilterModel::lp24),
        DP_FILTER_SPECS(2, 150.0f, 0.15f, hba::dsp::FilterModel::hp12),

        detail::mutates(0.25f, detail::choice(P::routing, "routing", "Routing", choices::routing, 0, S::circuit)),
        // Which filter the circuit leans on (dp/circuit.h): -100% is Filter 1 alone, +100% Filter 2 alone.
        detail::mutates(0.32f, detail::bipolar(P::balance, "balance", "Balance", 0.0f, S::circuit)),
        // Filter 2's cutoff moves with whatever moves Filter 1's (dp/circuit.h: linkedCutoff).
        detail::mutates(0.20f, detail::toggle(P::link, "link", "Link", false, S::circuit)),
        detail::amount(P::mix, "mix", "Mix", 1.0f, S::output, 1.0f),
        detail::ranged(P::inputGain, "inputGain", "Input", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::outputGain, "outputGain", "Output", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::toggle(P::limit, "limit", "Limit", true, S::output),
        // The limiter's sample-peak ceiling.
        detail::ranged(P::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, Unit::dB, 1.0f, S::output),

        // How far the four Motion modulators move what they are routed to (their sends, scaled together).
        detail::mutates(0.25f, detail::amount(P::motion, "motion", "Motion", 0.55f, S::motion)),
        // The envelope follower (the Env source): what it hears, and the times it takes to rise and to fall 90% of
        // the way to a new level (a one-pole each way, kFollowerTimeConstants time constants).
        detail::ranged(P::envSens, "envSens", "Env Sens", -12.0f, 24.0f, 6.0f, Unit::dB, 1.0f, S::follow, 12.0f),
        detail::mutates(0.25f, detail::ranged(P::envAttack, "envAttack", "Env Attack", 1.0f, 250.0f, 18.42f, Unit::ms,
                                              0.0f, S::follow)),
        detail::mutates(0.25f, detail::ranged(P::envRelease, "envRelease", "Env Release", 10.0f, 2000.0f, 322.4f,
                                              Unit::ms, 0.0f, S::follow)),
        detail::modSpeed(P::mod1Speed, "mod1Speed", "Mod 1 Speed"),
        detail::modSpeed(P::mod2Speed, "mod2Speed", "Mod 2 Speed"),
        detail::modSpeed(P::mod3Speed, "mod3Speed", "Mod 3 Speed"),
        detail::modSpeed(P::mod4Speed, "mod4Speed", "Mod 4 Speed"),

        detail::setup(detail::choice(P::quality, "quality", "Quality", choices::quality, 1, S::setup)),
        // The Key source's glide: the time a new note takes to come 90% of the way (a one-pole on the note).
        detail::setup(detail::unrouted(
            detail::ranged(P::glide, "glide", "Glide", 0.0f, 700.0f, 41.45f, Unit::ms, 3.0f, S::setup))),
        detail::setup(detail::choice(P::envSource, "envSource", "Env Source", choices::envSource, 0, S::follow)),
    };
    constexpr std::array instruments{
        detail::mutates(0.22f, detail::choice(P::f1Instrument, "f1Instrument", "Filter 1 Instrument",
                                              choices::instrument, 0, S::filter1, false)),
        detail::mutates(0.22f, detail::choice(P::f2Instrument, "f2Instrument", "Filter 2 Instrument",
                                              choices::instrument, 0, S::filter2, false)),
    };
    return hba::core::joinRows(std::to_array(fixed),
                               // Mod 1 starts on, a bar long (it sweeps Filter 1: dp/modulation.h); the others off.
                               detail::lane(0, {.on = 1.0f, .rate = 5}), detail::lane(1, {.rate = 6, .phase = 90.0f}),
                               detail::lane(2, {.rate = 7, .phase = 180.0f}),
                               detail::lane(3, {.rate = 8, .phase = 270.0f}), instruments);
}
} // namespace detail

#undef DP_FILTER_SPECS

inline constexpr std::array<ParamSpec, kParamCount> kParams = detail::makeParamTable();

constexpr const ParamSpec& spec(ParamId id) noexcept {
    return kParams[std::min(static_cast<std::size_t>(id), static_cast<std::size_t>(kParamCount) - 1)];
}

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
static_assert(spec(filterParam(1, FilterField::cutoff)).key == "f2Cutoff" &&
                  spec(filterParam(0, FilterField::on)).key == "f1On" &&
                  spec(filterParam(1, FilterField::on)).key == "f2On" && static_cast<int>(ParamId::f1Cutoff) == 8 &&
                  static_cast<int>(ParamId::f2Cutoff) == 16,
              "each filter is a whole bank of eight, in FilterField's order");
static_assert(static_cast<int>(ParamId::routing) == kMacroCount + 2 * kFilterFieldCount &&
                  static_cast<int>(ParamId::motion) == kMacroCount + 3 * kFilterFieldCount &&
                  static_cast<int>(ParamId::quality) == kAutomatableCount,
              "the circuit and output, then Motion and the follower, each fill a bank of eight after the filters");
static_assert(choices::model[static_cast<std::size_t>(modelChoice(hba::dsp::FilterModel::ladder24))] == "Ladder 24");
static_assert(choices::modShape.size() == static_cast<std::size_t>(hba::dsp::LaneWaveform::adsr) + 1);

inline float clampValue(const ParamSpec& s, float v) noexcept HBA_NONBLOCKING {
    return hba::core::clampParam(v, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}
inline float toNormalised(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}
inline float fromNormalised(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

// How a parameter's value reads as text (hba/core/value_text.h): a bipolar range carries a sign; a cutoff shows
// its note and reads one ("A3").
constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    return {s.unit, s.min < 0.0f, s.id == ParamId::f1Cutoff || s.id == ParamId::f2Cutoff};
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

    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), static_cast<int>(s.min), static_cast<int>(s.max));
    }
    bool on(ParamId id) const noexcept HBA_NONBLOCKING { return (*this)[id] >= 0.5f; }
    void set(ParamId id, float v) noexcept HBA_NONBLOCKING { (*this)[id] = clampValue(spec(id), v); }

    bool operator==(const Params&) const = default;
};

std::optional<ParamId> findParam(std::string_view key);

// "2.40 kHz D7", "22%", "8.00 ms", "-0.3 dB", "90°", "×1.5", a choice's name, "On".
std::string formatValue(const ParamSpec& s, float real);
// A typed value, read the way formatValue writes it (and the shared forms: "2.4k", "0.5 s", "-3 dB", a note name
// for a cutoff, a choice's name, "on"/"off"). Clamped to the range; nothing if unreadable.
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace dp
