// SPDX-License-Identifier: AGPL-3.0-or-later
// The parameter table. The engine's Params, the plugin's host parameters, the editor's labels, the preset
// files and the modulation destinations all derive from it, so a parameter is defined exactly once.
//
// Conventions (the studio kit's): a "%" value is stored 0..1 and shown x100; `skew` maps the normalised
// position as real = min + span * norm^skew, with 0 meaning logarithmic; frequencies and times that span
// decades are logarithmic; phases are degrees and wrap. Every continuous parameter is a modulation
// destination unless its `mod` says none, with its scale, reach and when the engine reads it (all of Torus
// Glide's are read once per 32-sample control tick: ModTiming::block).
//
// Host order: the eight macros are parameters 0..7 (Push and Live's device bank map a plug-in's first eight
// to their first bank), then six more whole banks of eight automatable parameters (56 in all: Live shows an
// empty device panel above 64), then the setup choices and the four Motion modulators' settings, which hosts
// cannot automate (a macro or a route moves them).
#pragma once

#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/curve.h>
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

namespace tg {

inline constexpr int kVoiceCount = 5;
inline constexpr int kSceneCount = 4;
inline constexpr int kOctaveCount = 7;
inline constexpr int kPadProgramCount = 6;
inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, choice, toggle };

enum class Mode : std::uint8_t { spiral = 0, copedent = 1, mobius = 2 };
enum class SpiralDir : std::uint8_t { rise = 0, fall = 1, pendulum = 2 };
enum class GravityMode : std::uint8_t { scaleWells = 0, justIntonation = 1, hybrid = 2 };
enum class StaggerOrder : std::uint8_t { innerFirst = 0, lowToHigh = 1, highToLow = 2, outsideIn = 3 };
enum class TimbreKind : std::uint8_t {
    reese = 0,
    sine = 1,
    formant = 2,
    wavefold = 3,
    pulse = 4,
    glassBell = 5,
    superOrgan = 6
};
enum class FilterMode : std::uint8_t {
    lp12 = 0,
    lp24 = 1,
    bandpass = 2,
    neuroNotch = 3,
    postPole1 = 4,
    stagger5 = 5,
    freqShift = 6,
    variSlope = 7
};
inline constexpr int kFilterModeCount = 8;
enum class PadProgram : std::uint8_t { spiral = 0, mobius = 1, copedent = 2, abyss = 3, risset = 4, voidSpace = 5 };

// The Motion modulators' modes, as the shared lane modes ("Envelope" is the 1-Shot lane with Sustain and Loop).
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

// Where a parameter lives: the editor's pages and the matrix's destination groups.
enum class Section : std::uint8_t {
    macro,
    play,     // mode, key, scale, glide, retrig, output
    spiral,   // Spiral's loop, ratio, stack, bell, phase, Risset gate
    copedent, // the chord scenes' morph, gravity, stagger
    tone,     // timbre, detune, width, pulse width
    filter,
    drive,
    sub,
    space,
    envelope,
    pad,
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

    // Bank 2 (8..15): the instrument and its main tone.
    mode,
    rootKey,
    scale,
    timbre,
    filterHz,
    filterRes,
    drive,
    space,

    // Bank 3 (16..23): Spiral.
    spiralDir,
    loopBars,
    spiralRatio,
    spiralStack,
    bellCenter,
    bellWidth,
    phaseOffset,
    rissetGate,

    // Bank 4 (24..31): Copedent and Mobius.
    voicingPack,
    morph,
    morphAuto,
    gravity,
    gravityMode,
    stagger,
    staggerOrder,
    anchorSub,

    // Bank 5 (32..39): voices, sub and models.
    detune,
    width,
    pulseWidth,
    subAnchor,
    subWarmth,
    subCutoff,
    driveModel,
    filterMode,

    // Bank 6 (40..47): envelope, glide and output.
    glideMs,
    attackMs,
    releaseMs,
    retrig,
    limiter,
    outputDb,
    bypass,
    padProgram,

    // Bank 7 (48..55): the XY pad and the modulators' speeds (a performance control).
    padX,
    padY,
    padTouch,
    padHold,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    // Setup (not automatable).
    quality,
    mpeOut,
    mpeRange,
    keySwitch,

    // The four Motion modulators (musical lengths, feel, stepped Speed, swing, shape banks, envelopes).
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

// A Motion modulator's settings, in the order their parameters follow modNOn (Speed sits in the automatable
// bank 7, so a host can perform it).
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
    Section section = Section::play;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 3> mode{"Spiral", "Copedent",
                                                      "M\xc3\xb6"
                                                      "bius"};
inline constexpr std::array<std::string_view, 12> rootKey{"C",  "Db", "D",  "Eb", "E",  "F",
                                                          "Gb", "G",  "Ab", "A",  "Bb", "B"};
inline constexpr std::array<std::string_view, 9> scale{"Phrygian",   "Aeolian",    "Harmonic Min",
                                                       "Dorian",     "Lydian #11", "Whole Tone",
                                                       "Diminished", "Hirajoshi",  "Chromatic"};
// The oversampling factor the shaper runs at.
inline constexpr std::array<std::string_view, 3> quality{"2\xc3\x97", "4\xc3\x97", "8\xc3\x97"};
inline constexpr std::array<std::string_view, 3> spiralDir{"Rise", "Fall", "Pendulum"};
inline constexpr std::array<std::string_view, 6> loopBars{"1/2 Bar", "1 Bar", "2 Bars", "4 Bars", "8 Bars", "16 Bars"};
inline constexpr std::array<std::string_view, 5> spiralRatio{"Octave (2:1)", "Fifth (3:2)", "Tritone", "Minor 3rd",
                                                             "Bohlen-Pierce"};
inline constexpr std::array<std::string_view, 6> spiralStack{"Single Bass",  "Power Fifth",  "Phrygian b9",
                                                             "Tritone Dyad", "Quartal Dark", "Minor 9th"};
inline constexpr std::array<std::string_view, 8> voicingPack{"Phrygian Tension",
                                                             "Unison Bloom",
                                                             "Neo-Riemann PLR",
                                                             "Neuro Cluster",
                                                             "Slide Steel Dark",
                                                             "Quartal Drift",
                                                             "M\xc3\xb6"
                                                             "bius Dim7",
                                                             "M\xc3\xb6"
                                                             "bius Whole-Tone"};
inline constexpr std::array<std::string_view, 3> gravityMode{"Scale Wells", "Just Intonation", "Hybrid"};
inline constexpr std::array<std::string_view, 4> staggerOrder{"Inner First", "Low to High", "High to Low",
                                                              "Outside In"};
inline constexpr std::array<std::string_view, 7> timbre{"Reese Saw", "Pure Sine",  "Formant Choir", "Wavefold FM",
                                                        "Pulse Sub", "Glass Bell", "Super Organ"};
inline constexpr std::array<std::string_view, 11> driveModel{"Tube",         "West Fold", "Tri Fold",   "Sine Fold",
                                                             "Clip",         "Parabolic", "Asym 7:1",   "Asym 4:1",
                                                             "Digital Wrap", "Rectifier", "Soft Bounce"};
inline constexpr std::array<std::string_view, kFilterModeCount> filterMode{
    "LP 12", "LP 24", "Bandpass", "Neuro Notch", "Post-P1", "Stagger 5", "FreqShift", "VariSlope"};
inline constexpr std::array<std::string_view, 3> mpeRange{"12 st", "24 st", "48 st"};
inline constexpr std::array<std::string_view, kPadProgramCount> padProgram{"Spiral",
                                                                           "M\xc3\xb6"
                                                                           "bius",
                                                                           "Copedent",
                                                                           "Abyss",
                                                                           "Risset",
                                                                           "Void"};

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
// Beats per Spiral loop for each `loopBars` choice: 1/2 bar .. 16 bars.
inline constexpr std::array<double, 6> kLoopBarBeats{2.0, 4.0, 8.0, 16.0, 32.0, 64.0};
inline constexpr std::array<int, 3> kQualityFactors{2, 4, 8};
// MPE pitch-bend range choices (semitones).
inline constexpr std::array<float, 3> kMpeRanges{12.0f, 24.0f, 48.0f};
// Pitch ratio per Shepard cycle in semitones: Octave (12), Fifth (7.01955), Tritone (6), Minor 3rd (3),
// Bohlen-Pierce (10 of the tritave's 13 steps: 19.01955 * 10 / 13 = 14.63042).
inline constexpr std::array<double, 5> kSpiralRatioSemitones{12.0, 7.01955, 6.0, 3.0, 14.63042};

// The amplitude envelope is a one-pole on each side. Attack is the time to 90% of the note's level
// (2.3 time constants); Release the time to -60 dB (6.9 time constants).
inline constexpr double kAttackTimeConstants = 2.302585092994046;  // ln 10
inline constexpr double kReleaseTimeConstants = 6.907755278982137; // ln 1000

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

#define TG_MOD_SPECS(N, ON, RATE, SHAPE)                                                                               \
    detail::setup(detail::toggle(ParamId::mod##N##On, "mod" #N "On", "Mod " #N " On", ON, Section::motion)),           \
        detail::setup(detail::choice(ParamId::mod##N##Rate, "mod" #N "Rate", "Mod " #N " Length", choices::modRate,    \
                                     RATE, Section::motion)),                                                          \
        detail::setup(detail::ranged(ParamId::mod##N##Phase, "mod" #N "Phase", "Mod " #N " Phase", 0.0f, 360.0f, 0.0f, \
                                     Unit::degrees, 1.0f, Section::motion, 180.0f)),                                   \
        detail::setup(detail::amount(ParamId::mod##N##Depth, "mod" #N "Depth", "Mod " #N " Depth", 1.0f,               \
                                     Section::motion, 1.0f)),                                                          \
        detail::setup(detail::choice(ParamId::mod##N##Shape, "mod" #N "Shape", "Mod " #N " Shape", choices::modShape,  \
                                     SHAPE, Section::motion)),                                                         \
        detail::setup(detail::choice(ParamId::mod##N##Follow, "mod" #N "Follow", "Mod " #N " Follow",                  \
                                     choices::modFollow, 0, Section::motion)),                                         \
        detail::setup(detail::choice(ParamId::mod##N##Ratio, "mod" #N "Ratio", "Mod " #N " Ratio", choices::modRatio,  \
                                     3, Section::motion)),                                                             \
        detail::setup(detail::choice(ParamId::mod##N##Mode, "mod" #N "Mode", "Mod " #N " Mode", choices::modMode, 0,   \
                                     Section::motion)),                                                                \
        detail::setup(detail::ranged(ParamId::mod##N##Hz, "mod" #N "Hz", "Mod " #N " Rate", hba::dsp::kLaneFloorHz,    \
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

// Mutate (detail::mutates) varies the tone, filter, drive, bell, Risset gate, pedal stagger and the envelope. It leaves
// alone the macros, the mode, key and scale, the loop and spiral, the voicing pack, Morph and Scale Gravity (a morph
// held between scenes, or a weaker pull, plays out of key), Stereo Space (the halo's and chorus' mix), the sub's anchor
// and crossover, the pad, the modulators, the voicing and the output.
namespace detail {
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

        detail::choice(P::mode, "mode", "Mode", choices::mode, 0, S::play),
        detail::choice(P::rootKey, "rootKey", "Root Key", choices::rootKey, 5, S::play), // F
        detail::choice(P::scale, "scale", "Scale", choices::scale, 0, S::play),          // Phrygian
        detail::choice(P::timbre, "timbre", "Timbre", choices::timbre, 0, S::tone),
        // The filter's cutoff (or a FreqShift's shift, 155 Hz per octave from 800 Hz), three octaves a full route.
        detail::mutates(0.15f, detail::ranged(P::filterHz, "filterHz", "Filter", 100.0f, 18000.0f, 2800.0f, Unit::hz,
                                              0.0f, S::filter, 3.0f)),
        detail::mutates(0.2f, detail::ranged(P::filterRes, "filterRes", "Resonance", 0.0f, 0.94f, 0.22f, Unit::percent,
                                             1.0f, S::filter, 0.5f)),
        // The ADAA shaper's drive (also the Wavefold and Glass Bell timbres' fold and the Post-P1 ladder's drive).
        detail::mutates(0.2f, detail::amount(P::drive, "drive", "ADAA Drive", 0.42f, S::drive, 0.5f)),
        detail::amount(P::space, "space", "Stereo Space", 0.28f, S::space, 0.5f),

        detail::choice(P::spiralDir, "spiralDir", "Direction", choices::spiralDir, 0, S::spiral),
        detail::choice(P::loopBars, "loopBars", "Loop Length", choices::loopBars, 3, S::spiral), // 4 Bars
        detail::choice(P::spiralRatio, "spiralRatio", "Spiral Ratio", choices::spiralRatio, 0, S::spiral),
        detail::choice(P::spiralStack, "spiralStack", "Spiral Stack", choices::spiralStack, 0, S::spiral),
        // The centre of Spiral's and Mobius' bell (Spiral's follows the root, 0.75 octave per octave).
        detail::mutates(0.15f, detail::ranged(P::bellCenter, "bellCenter", "Bell Center", 80.0f, 3200.0f, 320.0f,
                                              Unit::hz, 0.0f, S::spiral, 2.0f)),
        detail::mutates(0.2f, detail::ranged(P::bellWidth, "bellWidth", "Bell Width", 0.25f, 1.0f, 0.80f, Unit::percent,
                                             1.0f, S::spiral)),
        detail::unrouted(detail::amount(P::phaseOffset, "phaseOffset", "Phase Offset", 0.0f, S::spiral)),
        detail::mutates(0.15f, detail::amount(P::rissetGate, "rissetGate", "Risset Gate", 0.0f, S::spiral, 0.65f)),

        detail::choice(P::voicingPack, "voicingPack", "Voicing Pack", choices::voicingPack, 0, S::copedent),
        // The morph through the four scenes (Copedent: 0..1 across A..D; Mobius: an offset round the torus).
        detail::amount(P::morph, "morph", "Morph", 0.0f, S::copedent, 1.0f),
        // Möbius: the torus turns with the loop (once per loop, Morph an offset to the turn). Copedent ignores it.
        detail::toggle(P::morphAuto, "morphAuto", "Auto-Morph", true, S::copedent),
        detail::amount(P::gravity, "gravity", "Scale Gravity", 0.55f, S::copedent, 0.5f),
        detail::choice(P::gravityMode, "gravityMode", "Gravity Mode", choices::gravityMode, 0, S::copedent),
        detail::mutates(0.2f, detail::amount(P::stagger, "stagger", "Pedal Stagger", 0.38f, S::copedent)),
        detail::choice(P::staggerOrder, "staggerOrder", "Stagger Order", choices::staggerOrder, 0, S::copedent),
        detail::toggle(P::anchorSub, "anchorSub", "Anchor V1 Sub", false, S::copedent),

        // Each partial is two oscillators, this far apart in all (each half of it from the partial's pitch).
        detail::mutates(0.2f,
                        detail::ranged(P::detune, "detune", "Detune", 0.0f, 45.0f, 14.0f, Unit::cents, 1.0f, S::tone)),
        detail::mutates(0.15f, detail::amount(P::width, "width", "Stereo Width", 0.72f, S::tone, 0.5f)),
        // The Pulse Sub timbre's duty cycle.
        detail::mutates(0.2f, detail::ranged(P::pulseWidth, "pulseWidth", "Pulse Width", 0.05f, 0.95f, 0.5f,
                                             Unit::percent, 1.0f, S::tone)),
        detail::amount(P::subAnchor, "subAnchor", "Sub-Anchor", 0.78f, S::sub, 0.5f),
        detail::mutates(0.2f, detail::amount(P::subWarmth, "subWarmth", "Sub Warmth", 0.35f, S::sub, 0.5f)),
        // The LR4 crossover between the mono sub and the stereo body, one octave a full route.
        detail::ranged(P::subCutoff, "subCutoff", "Sub X-Over", 45.0f, 120.0f, 84.0f, Unit::hz, 0.0f, S::sub, 1.0f),
        detail::mutates(0.1f, detail::choice(P::driveModel, "driveModel", "Shaper", choices::driveModel, 0, S::drive)),
        detail::choice(P::filterMode, "filterMode", "Filter Mode", choices::filterMode, 0, S::filter),

        // The root's glide: the time a new key's pitch takes to come 90% of the way (a one-pole on pitch).
        detail::ranged(P::glideMs, "glideMs", "Key Glide", 0.0f, 1000.0f, 55.262f, Unit::ms, 2.0f, S::play),
        // Attack: the time to 90% of the note's level. Release: the time to -60 dB.
        detail::mutates(0.15f, detail::ranged(P::attackMs, "attackMs", "Attack", 2.5f, 3500.0f, 27.6f, Unit::ms, 0.0f,
                                              S::envelope)),
        detail::mutates(0.2f, detail::ranged(P::releaseMs, "releaseMs", "Release", 100.0f, 20000.0f, 1243.4f, Unit::ms,
                                             0.0f, S::envelope)),
        // Restarts the loop (Spiral's bank, Möbius' turn, the Risset gate) at each note that opens the gate; the
        // Motion modulators restart by their own mode (Retrig, Envelope, Free R).
        detail::toggle(P::retrig, "retrig", "Note Retrig", false, S::play),
        detail::toggle(P::limiter, "limiter", "True-Peak Lim", true, S::play),
        detail::ranged(P::outputDb, "outputDb", "Output", -24.0f, 6.0f, -3.0f, Unit::dB, 1.0f, S::play, 12.0f),
        detail::toggle(P::bypass, "bypass", "Bypass", false, S::play),
        detail::choice(P::padProgram, "padProgram", "Manifold Pad", choices::padProgram, 0, S::pad),

        detail::unrouted(detail::amount(P::padX, "padX", "Pad X", 0.5f, S::pad)),
        detail::unrouted(detail::amount(P::padY, "padY", "Pad Y", 0.5f, S::pad)),
        detail::toggle(P::padTouch, "padTouch", "Pad Touch", false, S::pad),
        detail::toggle(P::padHold, "padHold", "Drone Hold", false, S::pad),
        detail::modSpeed(P::mod1Speed, "mod1Speed", "Mod 1 Speed"),
        detail::modSpeed(P::mod2Speed, "mod2Speed", "Mod 2 Speed"),
        detail::modSpeed(P::mod3Speed, "mod3Speed", "Mod 3 Speed"),
        detail::modSpeed(P::mod4Speed, "mod4Speed", "Mod 4 Speed"),

        detail::setup(detail::choice(P::quality, "quality", "Quality", choices::quality, 1, S::setup)),
        detail::setup(detail::toggle(P::mpeOut, "mpeOut", "MPE Out", true, S::setup)),
        detail::setup(detail::choice(P::mpeRange, "mpeRange", "MPE Range", choices::mpeRange, 2, S::setup)), // 48 st
        detail::setup(detail::toggle(P::keySwitch, "keySwitch", "KeySwitch C0", true, S::setup)),

        // Mod 1 and 2 start as a 4-bar ramp and a 2-bar triangle, drawn; Mod 3 and 4 off.
        TG_MOD_SPECS(1, true, 3, 6),
        TG_MOD_SPECS(2, true, 4, 6),
        TG_MOD_SPECS(3, false, 5, 0),
        TG_MOD_SPECS(4, false, 5, 0),
    }};
}
} // namespace detail

#undef TG_MOD_SPECS

inline constexpr std::array<ParamSpec, kParamCount> kParamSpecs = detail::makeParamTable();

constexpr const ParamSpec& spec(ParamId id) noexcept {
    return kParamSpecs[std::min(static_cast<std::size_t>(id), kParamCount - 1)];
}
constexpr const ParamSpec& specOf(ParamId id) noexcept { return spec(id); }
inline const std::array<ParamSpec, kParamCount>& paramSpecs() noexcept { return kParamSpecs; }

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
        if (s.kind == ParamKind::continuous && s.unit == Unit::none)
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
static_assert(spec(ParamId::loopBars).choices.size() == kLoopBarBeats.size());
static_assert(spec(ParamId::spiralRatio).choices.size() == kSpiralRatioSemitones.size());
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

// How a parameter's value reads as text (hba/core/value_text.h): a bipolar range carries a sign; the filter and
// the bell show their note.
constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    return {s.unit, s.min < 0.0f, s.id == ParamId::filterHz || s.id == ParamId::bellCenter};
}

// A Motion modulator's Speed: it plays in kLaneSpeeds' steps, so its text names the step (hba::dsp::laneSpeedLabel)
// and typing reads one (hba::dsp::parseLaneSpeed: "x2", "1/2", "half"...).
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
};

std::optional<ParamId> findParam(std::string_view key);

// "2.80 kHz F7", "22%", "27.6 ms", "-3.0 dB", "90°", "x1.5", a choice's name, "On".
std::string formatValue(const ParamSpec& s, float real);
// A typed value, read the way formatValue writes it (and the shared forms: "2.4k", "0.5 s", "-3 dB", "x2", a
// note name for the filter and bell, a choice's name, "on"/"off"). Clamped to the range; nothing if unreadable.
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace tg
