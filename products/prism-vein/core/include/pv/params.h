// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The parameter table. The engine's Params, the plugin's host parameters, the editor's labels, the preset files
// and the modulation destinations all derive from it, so a parameter is defined exactly once.
//
// Conventions (the studio kit's): a "%" value is stored 0..1 (or -1..1) and shown x100; `skew` maps the
// normalised position as real = min + span * norm^skew, with 0 meaning logarithmic; frequencies and times that
// span decades are logarithmic; phases are degrees and wrap. Every continuous parameter is a modulation
// destination unless its `mod` says none, with its scale and reach; all of Prism Vein's are read once per
// 32-sample control tick (ModTiming::block).
//
// Host order: the eight macros are parameters 0..7 (Push and Live's device bank map a plug-in's first eight to
// their first bank), then six more whole banks of eight automatable parameters (56 in all: Live shows an empty
// device panel above 64), then the setup choices and the four Motion modulators' settings, which hosts cannot
// automate (a macro or a route moves them).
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

namespace pv {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, choice, toggle };

// The colour engines: a modal resonator bank tuned to the chord, a bank of waveguide combs, a spectral vocoder
// whose carrier is the chord (or the sidechain), and a frozen spectral cloud.
enum class EngineMode : std::uint8_t { lattice = 0, comb = 1, vocoder = 2, freeze = 3 };
inline constexpr int kEngineCount = 4;
// The Lattice's partial series (pv/resonator.h partialRatio).
enum class Series : std::uint8_t { harmonic = 0, odd = 1, bell = 2, bar = 3 };
// The Vocoder's carrier: the sidechain, or the chord played by saws, pulses or noise shaped to its partials.
enum class Carrier : std::uint8_t { sidechain = 0, saw = 1, pulse = 2, noise = 3 };
enum class Progression : std::uint8_t { hold = 0, halfBar = 1, oneBar = 2, twoBars = 3, fourBars = 4 };
enum class ChordSource : std::uint8_t { progression = 0, midi = 1, midiElseProgression = 2 };
enum class Tuning : std::uint8_t { equal = 0, just = 1, neuro = 2 };
enum class LatencyMode : std::uint8_t { spectral = 0, zero = 1 };

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

// Where a parameter lives: the editor's pages and the matrix's destination groups.
enum class Section : std::uint8_t {
    macro,
    colour, // the engine, its mix, decay, shift and the partials
    engine, // what one engine alone uses: the Comb's drive, the Vocoder's carrier, Freeze
    chords, // the progression, octave, glide, tuning, MIDI hold
    space,  // width and spin
    vowel,  // the formant filter
    shield, // the transient shield
    sub,    // the crossover and the mono sub
    tame,   // the Bark auto-tame
    output, // grit, air, levels, the ceiling
    motion, // the Motion modulators
    setup,
};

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

    // Bank 2 (8..15): the colour.
    engine,
    color,
    decay,
    shift,
    tilt,
    damp,
    partials,
    stretch,

    // Bank 3 (16..23): what each engine has of its own.
    series,
    drive,
    detune,
    morph,
    bands,
    carrier,
    freeze,
    shimmer,

    // Bank 4 (24..31): the chords and the stereo field.
    progression,
    chord,
    octave,
    glideMs,
    width,
    spin,
    spinRate,
    vowel,

    // Bank 5 (32..39): the vowel, the shield, the sub and the tame.
    talk,
    size,
    shield,
    shieldSens,
    subLockHz,
    subLevelDb,
    tame,
    tameFocusHz,

    // Bank 6 (40..47): the output.
    tameSelect,
    grit,
    gritType,
    airDb,
    inputDb,
    outputDb,
    ceilingDb,
    limitOn,

    // Bank 7 (48..55): the modulators' speeds (a performance control) and the rest.
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,
    carrierTilt,
    hold,
    tuning,
    subMono,

    // Setup (not automatable).
    chordSource,
    latencyMode,
    quality,
    demo,

    // The four Motion modulators.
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
inline constexpr int kAutomatableCount = 56;

// A Motion modulator's settings, in the order their parameters follow modNOn (Speed sits in the automatable bank
// 7, so a host can perform it).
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
    // range).
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    Section section = Section::colour;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, kEngineCount> engine{"Lattice", "Comb", "Vocoder", "Freeze"};
inline constexpr std::array<std::string_view, 4> series{"Harmonic", "Odd", "Bell", "Bar"};
inline constexpr std::array<std::string_view, 4> carrier{"Sidechain", "Saw chord", "Pulse chord", "Noise"};
inline constexpr std::array<std::string_view, 5> progression{"Hold", "1/2 bar", "1 bar", "2 bars", "4 bars"};
inline constexpr std::array<std::string_view, 4> chord{"Chord 1", "Chord 2", "Chord 3", "Chord 4"};
inline constexpr std::array<std::string_view, 5> octave{"-2 oct", "-1 oct", "0 oct", "+1 oct", "+2 oct"};
inline constexpr std::array<std::string_view, 11> gritType{"Tube",         "Tape",      "Fold",       "West Fold",
                                                           "Clip",         "Parabolic", "Asym 7:1",   "Asym 4:1",
                                                           "Digital Wrap", "Rectifier", "Soft Bounce"};
inline constexpr std::array<std::string_view, 3> chordSource{"Progression", "MIDI", "MIDI, else progression"};
inline constexpr std::array<std::string_view, 3> tuning{"Equal", "Just", "Neuro"};
inline constexpr std::array<std::string_view, 2> latencyMode{"Spectral", "Zero"};
// The oversampling factor the grit runs at.
inline constexpr std::array<std::string_view, 3> quality{"1\xc3\x97", "2\xc3\x97", "4\xc3\x97"};

// The Motion modulators' choices (the shared lane vocabulary).
inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

// Quarter notes per Motion cycle for each length choice (32 bars .. 1/32).
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;
// Oversampling factors for the Quality choice.
inline constexpr std::array<int, 3> kQualityFactors{1, 2, 4};
// Quarter notes each chord of a progression lasts (Hold: forever).
inline constexpr std::array<double, 5> kProgressionQuarters{0.0, 2.0, 4.0, 8.0, 16.0};

namespace detail {
constexpr ParamSpec amount(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                           float reach = 0.0f) {
    return {
        .id = id, .key = key, .name = name, .def = def, .unit = Unit::percent, .modReach = reach, .section = section};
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
inline constexpr hba::core::LaneDesign kLaneDesign{.hzFloor = hba::dsp::kLaneFloorHz};
inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>(kLaneDesign);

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
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, hba::core::kLaneOrder, defaults, kLaneDesign),
        laneSpec);
}
} // namespace detail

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

        detail::mutates(0.22f, detail::choice(P::engine, "engine", "Engine", choices::engine, 0, S::colour)),
        // How much of the body is coloured: 0 the dry body, 1 the engine alone (level matched, pv/resonator.h).
        detail::amount(P::color, "color", "Color", 0.7f, S::colour),
        // The resonance's time to -60 dB at the bottom of the spectrum (Damp shortens the top): exact for the
        // Lattice's modes, the Comb's loop and the spectral tail. Three octaves a full route.
        detail::mutates(0.35f, detail::ranged(P::decay, "decay", "Decay", 30.0f, 12000.0f, 1200.0f, Unit::ms, 0.0f,
                                              S::colour, 3.0f)),
        // Transposes the chord the colour pulls toward, an octave each way a full route.
        detail::mutates(0.25f, detail::ranged(P::shift, "shift", "Shift", -24.0f, 24.0f, 0.0f, Unit::semitones, 1.0f,
                                              S::colour, 12.0f)),
        // The partials' level per octave up the series, relative to the fundamental.
        detail::mutates(0.32f,
                        detail::ranged(P::tilt, "tilt", "Tilt", -12.0f, 6.0f, -3.0f, Unit::dB, 1.0f, S::colour, 6.0f)),
        // How much faster the partials ring out an octave higher (pv/resonator.h modeT60).
        detail::mutates(0.35f, detail::amount(P::damp, "damp", "Damp", 0.35f, S::colour)),
        // How many partials each chord note rings with (a fraction fades the last one in).
        detail::mutates(0.35f, detail::ranged(P::partials, "partials", "Partials", 1.0f, 16.0f, 10.0f, Unit::none, 1.0f,
                                              S::colour, 6.0f)),
        // Bends the series: partial n at n^(1 + Stretch/2) of the note (pv/resonator.h partialRatio).
        detail::mutates(0.32f, detail::amount(P::stretch, "stretch", "Stretch", 0.0f, S::colour, 0.5f)),

        detail::mutates(0.25f, detail::choice(P::series, "series", "Series", choices::series, 0, S::colour)),
        // Saturation inside the Comb's loop: the resonance growls as it rings.
        detail::mutates(0.30f, detail::amount(P::drive, "drive", "Drive", 0.0f, S::engine)),
        // Each chord note's upper and lower voices pulled apart, half of it either way.
        detail::mutates(0.35f, detail::ranged(P::detune, "detune", "Detune", 0.0f, 50.0f, 8.0f, Unit::cents, 1.0f,
                                              S::colour, 25.0f)),
        // The Vocoder: 0 the input's envelope on the carrier, 1 a cross of the two.
        detail::mutates(0.35f, detail::amount(P::morph, "morph", "Morph", 0.35f, S::engine)),
        // The Vocoder's bands across 80 Hz .. 16 kHz.
        detail::mutates(0.30f, detail::unrouted(detail::ranged(P::bands, "bands", "Bands", 8.0f, 40.0f, 24.0f,
                                                               Unit::none, 1.0f, S::engine))),
        detail::choice(P::carrier, "carrier", "Carrier", choices::carrier, 1, S::engine),
        // Holds the colour: the Lattice and Comb ring on, the Vocoder keeps its frame, Freeze stops listening.
        detail::toggle(P::freeze, "freeze", "Freeze", false, S::engine),
        // The spectral engines' octave above, folded in.
        detail::mutates(0.32f, detail::amount(P::shimmer, "shimmer", "Shimmer", 0.15f, S::engine)),

        detail::choice(P::progression, "progression", "Progression", choices::progression, 0, S::chords),
        detail::choice(P::chord, "chord", "Chord", choices::chord, 0, S::chords),
        detail::choice(P::octave, "octave", "Octave", choices::octave, 2, S::chords),
        // The chord's glide to the next: the time to come 90% of the way (a one-pole on pitch).
        detail::ranged(P::glideMs, "glideMs", "Glide", 0.0f, 2000.0f, 60.0f, Unit::ms, 2.0f, S::chords, 500.0f),
        detail::mutates(0.30f, detail::amount(P::width, "width", "Width", 0.5f, S::space)),
        // Each partial's place in the stereo field turning at its own rate (golden ratios of Spin Rate).
        detail::mutates(0.35f, detail::amount(P::spin, "spin", "Spin", 0.0f, S::space)),
        detail::mutates(0.35f, detail::ranged(P::spinRate, "spinRate", "Spin Rate", 0.05f, 8.0f, 0.4f, Unit::hz, 0.0f,
                                              S::space, 2.0f)),
        // The vowel the formants speak: 0 A, 1 E, 2 I, 3 O, 4 U and every blend between.
        detail::mutates(0.40f,
                        detail::ranged(P::vowel, "vowel", "Vowel", 0.0f, 4.0f, 0.0f, Unit::none, 1.0f, S::vowel, 2.0f)),

        // How much of the colour speaks through the formants (0: none).
        detail::mutates(0.35f, detail::amount(P::talk, "talk", "Talk", 0.0f, S::vowel)),
        // Moves the formants up or down: a smaller or larger throat.
        detail::mutates(
            0.30f, detail::ranged(P::size, "size", "Size", -12.0f, 12.0f, 0.0f, Unit::semitones, 1.0f, S::vowel, 6.0f)),
        detail::mutates(0.25f, detail::amount(P::shield, "shield", "Shield", 0.5f, S::shield)),
        detail::amount(P::shieldSens, "shieldSens", "Sensitivity", 0.5f, S::shield),
        // The LR4 crossover under which the sound bypasses the colour (and is mono with Sub Mono), an octave a
        // full route.
        detail::ranged(P::subLockHz, "subLockHz", "Sub Lock", 40.0f, 300.0f, 110.0f, Unit::hz, 0.0f, S::sub, 1.0f),
        detail::ranged(P::subLevelDb, "subLevelDb", "Sub Level", -24.0f, 6.0f, 0.0f, Unit::dB, 1.0f, S::sub, 12.0f),
        detail::mutates(0.25f, detail::amount(P::tame, "tame", "Tame", 0.4f, S::tame)),
        detail::mutates(0.30f, detail::ranged(P::tameFocusHz, "tameFocusHz", "Tame Focus", 800.0f, 10000.0f, 3400.0f,
                                              Unit::hz, 0.0f, S::tame, 1.5f)),

        // How prominent a resonance must be before the tame cuts it.
        detail::mutates(0.25f, detail::amount(P::tameSelect, "tameSelect", "Select", 0.5f, S::tame)),
        detail::mutates(0.28f, detail::amount(P::grit, "grit", "Grit", 0.12f, S::output)),
        detail::mutates(0.25f, detail::choice(P::gritType, "gritType", "Shaper", choices::gritType, 0, S::output)),
        detail::mutates(0.25f,
                        detail::ranged(P::airDb, "airDb", "Air", -6.0f, 9.0f, 1.0f, Unit::dB, 1.0f, S::output, 6.0f)),
        detail::ranged(P::inputDb, "inputDb", "Input", -18.0f, 18.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::outputDb, "outputDb", "Output", -18.0f, 12.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::ceilingDb, "ceilingDb", "Ceiling", -6.0f, 0.0f, -0.3f, Unit::dB, 1.0f, S::output, 3.0f),
        detail::toggle(P::limitOn, "limitOn", "Limit", true, S::output),

        detail::modSpeed(P::mod1Speed, "mod1Speed", "Mod 1 Speed"),
        detail::modSpeed(P::mod2Speed, "mod2Speed", "Mod 2 Speed"),
        detail::modSpeed(P::mod3Speed, "mod3Speed", "Mod 3 Speed"),
        detail::modSpeed(P::mod4Speed, "mod4Speed", "Mod 4 Speed"),
        // The Vocoder carrier's tilt per octave before the input's envelope is laid on it.
        detail::mutates(0.30f, detail::ranged(P::carrierTilt, "carrierTilt", "Carrier Tilt", -6.0f, 6.0f, 0.0f,
                                              Unit::dB, 1.0f, S::engine, 3.0f)),
        // MIDI: the chord stays when the keys are let go, until the next chord.
        detail::toggle(P::hold, "hold", "Hold", false, S::chords),
        detail::choice(P::tuning, "tuning", "Tuning", choices::tuning, 0, S::chords),
        detail::toggle(P::subMono, "subMono", "Sub Mono", true, S::sub),

        detail::setup(detail::choice(P::chordSource, "chordSource", "Chords From", choices::chordSource, 2, S::setup)),
        detail::setup(detail::choice(P::latencyMode, "latencyMode", "Latency", choices::latencyMode, 0, S::setup)),
        detail::setup(detail::choice(P::quality, "quality", "Quality", choices::quality, 1, S::setup)),
        detail::setup(detail::toggle(P::demo, "demo", "Demo Loop", false, S::setup)),
    };
    return hba::core::joinRows(std::to_array(fixed),
                               // Mod 1 a slow sine, Mod 2 a triangle; Mod 3 and 4 off.
                               detail::lane(0, {.on = 1.0f, .rate = 4}), detail::lane(1, {.rate = 5, .shape = 1}),
                               detail::lane(2, {.rate = 6}), detail::lane(3, {.rate = 7}));
}
} // namespace detail

inline constexpr std::array<ParamSpec, kParamCount> kParamSpecs = detail::makeParamTable();

constexpr const ParamSpec& spec(ParamId id) noexcept {
    return kParamSpecs[std::min(static_cast<std::size_t>(id), kParamCount - 1)];
}

namespace detail {
constexpr int automatableCount() {
    int n = 0;
    for (const auto& s : kParamSpecs)
        n += s.automatable ? 1 : 0;
    return n;
}
constexpr bool automatableComeFirst() {
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i)
        if (kParamSpecs[i].automatable != (i < static_cast<std::size_t>(kAutomatableCount)))
            return false;
    return true;
}
constexpr bool tableIsValid() {
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i) {
        const auto& s = kParamSpecs[i];
        if (static_cast<std::size_t>(s.id) != i || s.key.empty() || s.name.empty())
            return false;
        if (!(s.min < s.max) || s.def < s.min || s.def > s.max || s.skew < 0.0f)
            return false;
        if (s.skew == 0.0f && s.min <= 0.0f)
            return false;
        if (s.kind != ParamKind::continuous && s.choices.size() != static_cast<std::size_t>(s.max) + 1)
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (kParamSpecs[j].key == s.key || kParamSpecs[j].name == s.name)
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
static_assert(detail::tableIsValid(), "parameter table is inconsistent (order, ranges, unique keys and names)");
// Ableton Live opens a plug-in with more than 64 automatable parameters to an empty device panel.
static_assert(detail::automatableCount() == kAutomatableCount && kAutomatableCount <= 64 && kAutomatableCount % 8 == 0,
              "at most 64 automatable parameters, in whole banks of eight");
static_assert(detail::automatableComeFirst(), "the automatable parameters come first, the setup after them");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7 &&
                  spec(ParamId::macro8).key == "macro8" && spec(macroParam(3)).key == "macro4",
              "the eight macros are the first eight parameters");
static_assert(detail::modParamsMatch(), "modParam(mod, field) names the field's parameter");
static_assert(spec(ParamId::quality).choices.size() == kQualityFactors.size());
static_assert(spec(ParamId::progression).choices.size() == kProgressionQuarters.size());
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

// How a parameter's value reads as text (hba/core/value_text.h): a bipolar range carries a sign.
constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept { return {s.unit, s.min < 0.0f, false}; }

// A Motion modulator's Speed: it plays in kLaneSpeeds' steps, so its text names the step.
constexpr bool isModSpeed(ParamId id) noexcept { return id >= ParamId::mod1Speed && id <= ParamId::mod4Speed; }

struct Params {
    std::array<float, kParamCount> values{};

    static constexpr Params defaults() noexcept {
        Params p;
        for (std::size_t i = 0; i < kParamCount; ++i)
            p.values[i] = kParamSpecs[i].def;
        return p;
    }

    constexpr float& operator[](ParamId id) noexcept { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept { return values[static_cast<std::size_t>(id)]; }

    float real(ParamId id) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround(real(id))), static_cast<int>(s.min), static_cast<int>(s.max));
    }
    bool flag(ParamId id) const noexcept HBA_NONBLOCKING { return real(id) >= 0.5f; }
    // Clamped to the parameter's range (a choice to a whole index).
    void set(ParamId id, float v) noexcept HBA_NONBLOCKING {
        values[static_cast<std::size_t>(id)] = clampValue(spec(id), v);
    }
    bool operator==(const Params&) const = default;
};

constexpr int qualityFactor(const Params& p) noexcept {
    return kQualityFactors[static_cast<std::size_t>(p.choice(ParamId::quality))];
}

std::optional<ParamId> findParam(std::string_view key);

// "1.20 s", "70%", "-3.0 dB/oct", "+7.0 st", "E-I 40%", "10.0", a choice's name, "On".
std::string formatValue(const ParamSpec& s, float real);
// A typed value, read the way formatValue writes it (and the shared forms: "2.4k", "0.5 s", "-3 dB", "x2", a vowel
// "I", a choice's name, "on"/"off"). Clamped to the range; nothing if unreadable.
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace pv
