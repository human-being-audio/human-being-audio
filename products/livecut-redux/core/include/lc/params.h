// SPDX-License-Identifier: GPL-3.0-or-later
// Livecut Redux's parameter table. The engine's settings, the plugin's host parameters, the editor's labels, the
// preset files and the modulation destinations all derive from it, so a parameter is defined exactly once.
//
// Conventions (the studio kit's): a "%" value is stored 0..1 (or -1..1) and shown x100; `skew` maps the normalised
// position as real = min + span * norm^skew, with 0 meaning logarithmic; frequencies and times that span decades
// are logarithmic. A whole-number value (bars, repeats, semitones, the seed) is continuous with `integer` set: the
// engine rounds it, and its text shows the whole number that plays.
//
// Every continuous parameter is a modulation destination unless its `mod` says none. When a destination is read
// decides what modulating it means (ModTiming):
// - `hit`: the cut procedure's own settings and every per-cut effect are read once at the start of each block of
//   cuts, at the block's own musical position (the routes, the Motion modulators at that beat, the Phrase source
//   at that point of the phrase). A block plays the values it took until the next. The editor's forecast reads
//   them the same way, so the phrase it draws is the phrase that plays.
// - `block`: read once per processing block (the output's mix and level, the spectral mix, the fade, the swing).
//
// The eight macro IDs come first. Featured rows guide controller layouts. hostTable decides automation.
#pragma once

#include <hba/core/automation.h>

#include "lc/slice_envelope.h"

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

namespace lc {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 2;
inline constexpr int kResonatorVoices = 4;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, choice, toggle };

// The eight cutting modes: three classic procedures (CutProc11, WarpCut, SQPusher), Bounce, Rush, Loops,
// Flip and Tape.
enum class Procedure : std::uint8_t { cutProc11, warpCut, sqPusher, bounce, rush, loops, flip, tape };
// What a hit of the track is, as the engine hears it: other is a hat, a ghost note or anything else, and layered a kick
// with a snare, a clap or a loud hat on top.
enum class Drum : std::uint8_t { other, kick, snare, layered };
// Which of the track's drums Flip lays on its new rhythm.
enum class FlipHits : std::uint8_t { any, backbeat, kicks, snares, hats };
inline constexpr int kProcedureCount = 8;
inline constexpr int kPadPositions = 257; // both ends and every binary division through 1/256
inline constexpr int kLastPin = 1 + 10 * 3 * kPadPositions * kPadPositions;
// Always: Livecut cuts while the host plays. Held: it cuts while Cut is held (the stage, a MIDI note, the Cut
// parameter) or latched, from the next unit of its grid, and lets go on the next beat or bar (Quantize).
enum class Play : std::uint8_t { always, held };
enum class FilterType : std::uint8_t { lowPass, bandPass, highPass, suction, sweep };
enum class TapeLayout : std::uint8_t { cycle, stops, splice };

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

// Where a parameter lives: the editor's pages and the matrix's destination groups.
enum class Section : std::uint8_t {
    macro,
    phrase,    // the grid, phrase lengths, seed, swing, straight, how it plays, hold
    cutProc11, // each mode's own settings
    warpCut,
    sqPusher,
    bounce,
    rush,
    loops,
    grain,
    tape,
    slice,  // the slice envelope (de-click, attack, release, curve, gates, repeat decay) and scatter (gain, pan, pitch,
            // accent)
    glitch, // the crusher, comb, and ring / frequency shift
    impact, // the slice filter, drive and transient shaper
    resonance,
    output,
    motion,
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

    // Bank 2 (8..15): what cuts, performance, and the output.
    procedure,
    grid,
    play,
    held,
    latch,
    hold,
    mix,
    output,

    // Bank 3 (16..23): the phrase and slice envelope.
    phraseMin,
    phraseMax,
    seed,
    declick,
    sliceAttack,
    sliceRelease,
    gate,
    fillGate,

    // Bank 4 (24..31): CutProc11 and WarpCut.
    stutter,
    stutterArea,
    repeatsMin,
    repeatsMax,
    warpSlices,
    warpEven,
    warpRitard,
    warpAccel,

    // Bank 5 (32..39): SQPusher, Bounce and Rush.
    activity,
    bounce,
    ratchet,
    climb,
    halftime,
    rollBeats,
    rollCurve,
    rollPitch,

    // Bank 6 (40..47): every slice's scatter, and Loops.
    ampMin,
    ampMax,
    panMin,
    panMax,
    pitchMin,
    pitchMax,
    loopLength,
    loopDepth,

    // Bank 7 (48..55): effects and groove a performer reaches for.
    filterCutoff,
    filterQ,
    driveDb,
    shiftHz,
    resonatorMix,
    freeze,
    swing,
    accent,

    // Bank 8 (56..63).
    subAnchor,
    repeatDecay,
    mod1Speed,
    mod2Speed,
    reverse,
    crusher,
    comb,
    tapeDensity,

    // Not featured: a macro or a route moves the continuous ones.
    quantize,
    straight,
    sliceCurve,
    limiter,
    mode,
    attackAlign,
    attackThreshold,

    bitsMin,
    bitsMax,
    rateMin,
    rateMax,
    combType,
    combFeedback,
    delayMin,
    delayMax,

    filterOn,
    filterType,
    filterChance,
    filterEnv,
    filterRepeat,
    filterMix,
    squeeze,
    tailLevel,
    tailDecay,
    driveOn,
    driveMode,
    driveChance,
    driveEnv,
    driveRepeat,
    driveMix,
    transientOn,
    transientChance,
    transientAttack,
    transientSustain,
    transientTime,
    transientMix,
    impactAttack,
    impactDecay,

    grainActivity,
    grainSize,
    grainDensity,
    grainSpread,
    grainPitch,
    grainPan,
    tapeLayout,
    tapeStart,
    tapeEnd,
    tapeCurve,
    tapeCycle,
    tapeAlternate,
    tapeStop,
    shiftOn,
    shiftMode,
    shiftChance,
    shiftEnv,
    shiftRepeat,
    shiftMix,

    resonatorOn,
    resonatorRoot,
    resonatorDecay,
    resonatorExcite,
    interval1,
    interval2,
    interval3,
    interval4,
    weight1,
    weight2,
    weight3,
    weight4,
    effectOrder,
    spectral,
    smear,
    spectralMix,

    // The two Motion modulators (their Speed sits in bank 8).
    mod1On,
    mod1Rate,
    mod1Phase,
    mod1Depth,
    mod1Shape,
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
    mod2Mode,
    mod2Hz,
    mod2Sustain,
    mod2Loop,
    mod2Feel,
    mod2Swing,
    gesture,
    pin1,
    pin2,
    pin3,
    pin4,
    pin5,
    pin6,
    pin7,
    pin8,
    pin9,
    pin10,
    pin11,
    pin12,
    flipChance,
    flipEnd,
    flipPattern,
    flipReach,
    samplerMix,
    samplerClock,
    grainMix,
    spliceChance,
    spliceEnd,
    splicePattern,
    spliceBrake,
    glitchBypass,
    returnGesture,
    playerLocal,
    playerChance,
    playerEnd,
    playerX,
    playerY,
    padMode,
    padClock,
    padTrigger,
    padLaunch,
    padRelease,
    padProtect,
    padDefault,
    padLength,
    padDepth,
    padGate,
    padPitch,
    padScatter,
    padGroove,
    padStretch,
    padDecay,
    syncSamples,
    padMove1,
    padMask1,
    padMove2,
    padMask2,
    padMove3,
    padMask3,
    padMove4,
    padMask4,
    padMove5,
    padMask5,
    padMove6,
    padMask6,
    padMove7,
    padMask7,
    padMove8,
    padMask8,
    flipHits,
    cutGroove,
    humanise,
    pitchMode,
    midiNotes,

    count
};

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);
// The featured parameters: the first 64, in eight banks of eight, the macros first.
inline constexpr int kFeaturedCount = 64;

// A Motion modulator's settings, in the order their parameters follow modNOn (Speed sits in bank 8).
enum class ModField : std::uint8_t { on, rate, phase, depth, shape, mode, hz, sustain, loop, feel, swing, speed };
inline constexpr int kModParamStride = 11; // the fields stored from modNOn (all but speed)

constexpr ParamId modParam(int mod, ModField field) noexcept {
    const int m = std::clamp(mod, 0, kModCount - 1);
    if (field == ModField::speed)
        return static_cast<ParamId>(static_cast<int>(ParamId::mod1Speed) + m);
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + m * kModParamStride + static_cast<int>(field));
}
constexpr ParamId macroParam(int macro) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}
constexpr ParamId intervalParam(int voice) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::interval1) + std::clamp(voice, 0, kResonatorVoices - 1));
}
constexpr ParamId weightParam(int voice) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::weight1) + std::clamp(voice, 0, kResonatorVoices - 1));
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
    bool featured = true;
    // A whole number: the engine plays it rounded, and its text shows the number that plays.
    bool integer = false;
    // How a route moves it (automatic: octaves on a log scale, else linear; a choice or toggle is never a
    // destination) and how far at full depth (0: two octaves on a log scale, else half the range).
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::hit;
    Section section = Section::phrase;
    // Share of travel a full-amount Mutate may move this control (0: never mutated).
    float mutate = 0.0f;
    bool automatable = true;
    int versionHint = 1;
};

namespace choices {
inline constexpr std::array<std::string_view, 3> padClock{"Locked", "Groove", "Free"};
inline constexpr std::array<std::string_view, 3> padTrigger{"Hold", "Latch", "Once"};
inline constexpr std::array<std::string_view, 4> padTimes{"1/16", "1/8", "Beat", "Bar"};
inline constexpr std::array<std::string_view, 4> padProtect{"Off", "One", "Two + four", "Every beat"};
inline constexpr std::array<std::string_view, 8> padNumbers{"1", "2", "3", "4", "5", "6", "7", "8"};
inline constexpr std::array<std::string_view, 3> padLengths{"4", "8", "16"};
inline constexpr std::array<std::string_view, 16> padMoves{
    "Eighth",  "Sixteenth",     "Ratchet",  "Reverse",    "Shuffle",   "Half time",      "Stretch", "Answer",
    "Quarter", "Thirty-second", "Backspin", "Snare roll", "Kick roll", "Scatter grains", "Freeze",  "Overtones"};

inline constexpr std::array<std::string_view, 12> gestures{
    "Off", "Phrase", "Stretch", "Reply", "CutProc11", "WarpCut", "SQPusher", "Bounce", "Rush", "Loops", "Flip", "Tape"};
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, kProcedureCount> procedure{"CutProc11", "WarpCut", "SQPusher", "Bounce",
                                                                         "Rush",      "Loops",   "Flip",     "Tape"};
inline constexpr std::array<std::string_view, 5> flipHits{"Any", "Backbeat", "Kicks", "Snares", "Hats"};
// The first eight capture IDs stay in procedure order, followed by the three performance-only modes.
inline constexpr std::uint8_t padCapture = 11;
constexpr std::string_view captureName(std::size_t code) noexcept {
    if (code == padCapture)
        return "Pads";
    if (code < procedure.size())
        return procedure[code];
    return code < procedure.size() + 3 ? gestures[1 + code - procedure.size()] : "Unknown";
}
// Units a bar: the grid every cut is a whole number of.
inline constexpr std::array<std::string_view, 7> grid{"6", "8", "12", "16", "18", "24", "32"};
inline constexpr std::array<std::string_view, 2> play{"Always", "Held"};
inline constexpr std::array<std::string_view, 2> quantize{"Beat", "Bar"};
inline constexpr std::array<std::string_view, 2> pitchMode{"Tape", "Stretch"};
inline constexpr std::array<std::string_view, 3> sliceCurve{"Smooth", "Tight", "Linear"};
inline constexpr std::array<std::string_view, 3> loopLength{"1 bar", "1/2 bar", "1/4 bar"};
inline constexpr std::array<std::string_view, 2> mode{"Live", "Studio"};
inline constexpr std::array<std::string_view, 2> combType{"Feedforward", "Feedback"};
inline constexpr std::array<std::string_view, 5> filterType{"Low-pass", "Band-pass", "High-pass", "Suction", "Sweep"};
inline constexpr std::array<std::string_view, 6> driveMode{"Drive",     "Wavefold",    "Digital Wrap",
                                                           "Rectifier", "Soft Bounce", "Asym 4:1"};
inline constexpr std::array<std::string_view, 3> tapeLayout{"Cycle", "Stops", "Splice"};
inline constexpr std::array<std::string_view, 2> tapeCurve{"Linear", "Smooth"};
inline constexpr std::array<std::string_view, 4> beats{"1/2 beat", "1 beat", "2 beats", "4 beats"};
inline constexpr std::array<std::string_view, 2> shiftMode{"Ring", "Shift"};
inline constexpr std::array<std::string_view, 3> effectOrder{"Impact, Resonator, Shift", "Resonator, Impact, Shift",
                                                             "Impact, Shift, Resonator"};
// The Motion modulators' choices (the shared lane vocabulary). In Livecut the "note" a lane restarts from is the
// phrase: Retrig restarts at every phrase, Envelope runs once from each.
inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

constexpr ParamId padMove(int i) noexcept { return static_cast<ParamId>(static_cast<int>(ParamId::padMove1) + 2 * i); }
constexpr ParamId padMask(int i) noexcept { return static_cast<ParamId>(static_cast<int>(ParamId::padMask1) + 2 * i); }

// Units a bar for each Grid choice.
inline constexpr std::array<int, 7> kGridUnits{6, 8, 12, 16, 18, 24, 32};
// The Loops procedure's outer loop, as a share of the bar, for each Loop choice.
inline constexpr std::array<double, 3> kLoopBars{1.0, 0.5, 0.25};
// Beats for each of the beat-length choices (a tape cycle, a tape stop).
inline constexpr std::array<double, 4> kBeatChoices{0.5, 1.0, 2.0, 4.0};
// Quarter notes per Motion cycle for each length choice (32 bars .. 1/32).
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;
// Sub Anchor: below this it is off.
inline constexpr float kSubAnchorOffBelowHz = 40.0f;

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
constexpr ParamSpec whole(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                          Unit unit, Section section, float reach = 0.0f) {
    ParamSpec s = ranged(id, key, name, min, max, def, unit, 1.0f, section, reach);
    s.integer = true;
    return s;
}
constexpr ParamSpec choice(ParamId id, std::string_view key, std::string_view name,
                           std::span<const std::string_view> list, int def, Section section) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::choice,
            .max = static_cast<float>(list.size() - 1),
            .def = static_cast<float>(def),
            .choices = list,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec toggle(ParamId id, std::string_view key, std::string_view name, bool def, Section section) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = choices::offOn,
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
constexpr ParamSpec perBlock(ParamSpec s) {
    s.timing = ModTiming::block;
    return s;
}
constexpr ParamSpec vary(ParamSpec s, float share) {
    s.mutate = share;
    return s;
}
constexpr ParamSpec hinted(int versionHint, ParamSpec s) {
    s.versionHint = versionHint;
    return s;
}
constexpr ParamSpec macro(ParamId id, std::string_view key, std::string_view name) {
    return perBlock(unrouted(amount(id, key, name, 0.0f, Section::macro)));
}
constexpr ParamSpec modSpeed(ParamId id, std::string_view key, std::string_view name) {
    // Read in kLaneSpeeds' steps (hba::dsp::laneSpeedStep), so a swept speed stays on the bar.
    return perBlock(ranged(id, key, name, hba::dsp::kLaneSpeedMin, hba::dsp::kLaneSpeedMax, 1.0f, Unit::ratio, 0.0f,
                           Section::motion, 2.0f));
}
} // namespace detail

namespace detail {
// Livecut's lanes have no Follow or Ratio.
inline constexpr std::array<hba::core::LaneField, 11> kLaneOrder{
    hba::core::LaneField::on,    hba::core::LaneField::rate, hba::core::LaneField::phase, hba::core::LaneField::depth,
    hba::core::LaneField::shape, hba::core::LaneField::mode, hba::core::LaneField::hz,    hba::core::LaneField::sustain,
    hba::core::LaneField::loop,  hba::core::LaneField::feel, hba::core::LaneField::swing};
// The lane's rows sit in kLaneOrder from modNOn.
constexpr ParamId laneParam(const hba::core::LaneRow& row) {
    int index = 0;
    while (kLaneOrder[static_cast<std::size_t>(index)] != row.field)
        ++index;
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + row.lane * kModParamStride + index);
}
inline constexpr hba::core::LaneDesign kLaneDesign{.hzFloor = hba::dsp::kLaneFloorHz};
inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>(kLaneDesign);

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    ParamSpec s{.id = laneParam(row),
                .key = row.key,
                .name = row.name,
                .min = row.min,
                .max = row.max,
                .def = row.def,
                .featured = false,
                .mod = ModScale::automatic,
                .timing = ModTiming::block,
                .section = Section::motion};
    const auto discrete = [&s](ParamKind kind, std::span<const std::string_view> labels) {
        s.kind = kind;
        s.max = static_cast<float>(labels.size() - 1);
        s.choices = labels;
        s.mod = ModScale::none;
        s.timing = ModTiming::hit;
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
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, kLaneOrder, defaults, kLaneDesign), laneSpec);
}
} // namespace detail

namespace detail {
// Defaults are the engine's own, so a preset that leaves a parameter out plays the engine's default.
constexpr std::array<ParamSpec, kParamCount> makeParamTable() {
    using P = ParamId;
    using S = Section;
    using U = Unit;
    constexpr ParamSpec fixed[]{
        detail::macro(P::macro1, "macro1", "Macro 1"),
        detail::macro(P::macro2, "macro2", "Macro 2"),
        detail::macro(P::macro3, "macro3", "Macro 3"),
        detail::macro(P::macro4, "macro4", "Macro 4"),
        detail::macro(P::macro5, "macro5", "Macro 5"),
        detail::macro(P::macro6, "macro6", "Macro 6"),
        detail::macro(P::macro7, "macro7", "Macro 7"),
        detail::macro(P::macro8, "macro8", "Macro 8"),

        detail::vary(detail::choice(P::procedure, "procedure", "Procedure", choices::procedure, 0, S::phrase), 0.2f),
        detail::vary(detail::choice(P::grid, "grid", "Grid", choices::grid, 1, S::phrase), 0.25f), // 8 units a bar
        detail::choice(P::play, "play", "Play", choices::play, 0, S::phrase),
        // The performer's hand: excluded from undo and A/B (isPerformanceParameter).
        detail::toggle(P::held, "held", "Cut", false, S::phrase),
        detail::toggle(P::latch, "latch", "Latch", false, S::phrase),
        // Audio Hold: holds the last whole phrase (or completed bar) as cut and plays it on.
        detail::toggle(P::hold, "hold", "Hold", false, S::phrase),
        detail::perBlock(detail::amount(P::mix, "mix", "Mix", 1.0f, S::output)),
        detail::perBlock(
            detail::ranged(P::output, "output", "Output", -24.0f, 24.0f, 0.0f, U::dB, 1.0f, S::output, 12.0f)),

        // Bank 3: the phrase and slice envelope.
        detail::vary(detail::whole(P::phraseMin, "phraseMin", "Shortest", 1.0f, 8.0f, 1.0f, U::none, S::phrase, 3.5f),
                     0.35f),
        detail::vary(detail::whole(P::phraseMax, "phraseMax", "Longest", 1.0f, 8.0f, 4.0f, U::none, S::phrase, 3.5f),
                     0.35f),
        // Every phrase reseeds from the seed and its bar; changing it switches on the next beat.
        detail::vary(detail::unrouted(detail::whole(P::seed, "seed", "Seed", 1.0f, 999.0f, 1.0f, U::none, S::phrase)),
                     0.6f),
        // Overlap crossfade & micro-fade floor across slice boundaries.
        detail::perBlock(
            detail::ranged(P::declick, "declick", "De-click", 0.0f, 25.0f, 3.0f, U::ms, 2.0f, S::slice, 10.0f)),
        detail::vary(detail::perBlock(detail::ranged(P::sliceAttack, "sliceAttack", "Slice Attack", 0.0f, 100.0f, 0.0f,
                                                     U::ms, 2.5f, S::slice, 25.0f)),
                     0.2f),
        detail::vary(detail::perBlock(detail::ranged(P::sliceRelease, "sliceRelease", "Release", 0.0f, 200.0f, 0.0f,
                                                     U::ms, 2.5f, S::slice, 50.0f)),
                     0.25f),
        // The share of a regular cut that sounds, and of a stutter's, roll's or fill's.
        detail::vary(detail::amount(P::gate, "gate", "Gate", 1.0f, S::slice), 0.35f),
        detail::vary(detail::amount(P::fillGate, "fillGate", "Fill Gate", 1.0f, S::slice), 0.35f),

        // Bank 4: CutProc11 (odd-length cuts, repeated, and a stutter roll near the end of each phrase).
        detail::vary(detail::amount(P::stutter, "stutter", "Stutter", 0.8f, S::cutProc11), 0.5f),
        // A stutter may start once fewer than this many bars of the phrase remain.
        detail::vary(detail::amount(P::stutterArea, "stutterArea", "Stutter Area", 0.5f, S::cutProc11), 0.5f),
        detail::vary(
            detail::whole(P::repeatsMin, "repeatsMin", "Fewest", 0.0f, 4.0f, 0.0f, U::none, S::cutProc11, 2.0f), 0.4f),
        detail::vary(detail::whole(P::repeatsMax, "repeatsMax", "Most", 0.0f, 4.0f, 1.0f, U::none, S::cutProc11, 2.0f),
                     0.5f),
        // WarpCut: a block is a plain slice, or a roll that is even, accelerating or slowing.
        detail::vary(detail::amount(P::warpSlices, "warpSlices", "Slices", 0.3f, S::warpCut), 0.5f),
        detail::vary(detail::amount(P::warpEven, "warpEven", "Even", 0.5f, S::warpCut), 0.5f),
        detail::vary(detail::amount(P::warpRitard, "warpRitard", "Ritard", 0.5f, S::warpCut), 0.5f),
        // The ratio between successive cuts of a roll.
        detail::vary(detail::ranged(P::warpAccel, "warpAccel", "Accel", 0.5f, 0.999f, 0.9f, U::ratio, 1.0f, S::warpCut),
                     0.4f),

        // Bank 5: SQPusher (quavers and semiquavers, a transcribed fill on every phrase's last bar).
        detail::vary(detail::amount(P::activity, "activity", "SQPusher Activity", 0.5f, S::sqPusher), 0.5f),
        // Bounce: triplet bounces against the beat, a ratchet that climbs to close a phrase, the odd halftime bar.
        detail::vary(detail::amount(P::bounce, "bounce", "Bounce", 0.4f, S::bounce), 0.5f),
        detail::vary(detail::amount(P::ratchet, "ratchet", "Ratchet", 0.7f, S::bounce), 0.5f),
        detail::vary(detail::whole(P::climb, "climb", "Climb", 0.0f, 12.0f, 7.0f, U::semitones, S::bounce, 6.0f), 0.5f),
        detail::vary(detail::amount(P::halftime, "halftime", "Halftime", 0.15f, S::bounce), 0.35f),
        // Rush: the track, and a roll of whole beats into every bar line, even, rushing or dragging.
        detail::vary(detail::whole(P::rollBeats, "rollBeats", "Roll", 1.0f, 4.0f, 3.0f, U::none, S::rush, 3.0f), 0.5f),
        detail::vary(
            detail::ranged(P::rollCurve, "rollCurve", "Rush Curve", -1.0f, 1.0f, 0.0f, U::percent, 1.0f, S::rush),
            0.5f),
        detail::vary(
            detail::ranged(P::rollPitch, "rollPitch", "Rise", -1200.0f, 1200.0f, 0.0f, U::cents, 1.0f, S::rush, 600.0f),
            0.4f),

        // Bank 6: every slice's random gain, pan and pitch, between two bounds; and Loops.
        detail::vary(detail::amount(P::ampMin, "ampMin", "Gain Low", 1.0f, S::slice), 0.25f),
        detail::amount(P::ampMax, "ampMax", "Gain High", 1.0f, S::slice),
        detail::vary(detail::ranged(P::panMin, "panMin", "Pan Left", -1.0f, 1.0f, -0.2f, U::percent, 1.0f, S::slice),
                     0.3f),
        detail::vary(detail::ranged(P::panMax, "panMax", "Pan Right", -1.0f, 1.0f, 0.2f, U::percent, 1.0f, S::slice),
                     0.3f),
        detail::vary(detail::ranged(P::pitchMin, "pitchMin", "Pitch Low", -2400.0f, 2400.0f, 0.0f, U::cents, 1.0f,
                                    S::slice, 1200.0f),
                     0.2f),
        detail::vary(detail::ranged(P::pitchMax, "pitchMax", "Pitch High", -2400.0f, 2400.0f, 0.0f, U::cents, 1.0f,
                                    S::slice, 1200.0f),
                     0.2f),
        detail::vary(detail::choice(P::loopLength, "loopLength", "Loop", choices::loopLength, 1, S::loops), 0.35f),
        detail::vary(detail::whole(P::loopDepth, "loopDepth", "Depth", 0.0f, 3.0f, 2.0f, U::none, S::loops, 3.0f),
                     0.5f),

        // Bank 7: effects and groove.
        detail::vary(detail::ranged(P::filterCutoff, "filterCutoff", "Cutoff", 30.0f, 18000.0f, 12000.0f, U::hz, 0.0f,
                                    S::impact, 3.0f),
                     0.35f),
        detail::vary(
            detail::ranged(P::filterQ, "filterQ", "Resonance", 0.5f, 8.0f, 0.707f, U::none, 0.0f, S::impact, 1.5f),
            0.3f),
        detail::vary(detail::ranged(P::driveDb, "driveDb", "Drive", 0.0f, 30.0f, 6.0f, U::dB, 1.0f, S::impact, 15.0f),
                     0.25f),
        detail::vary(
            detail::ranged(P::shiftHz, "shiftHz", "Shift", -2000.0f, 2000.0f, 100.0f, U::hz, 1.0f, S::glitch, 500.0f),
            0.3f),
        detail::amount(P::resonatorMix, "resonatorMix", "Ring Mix", 1.0f, S::resonance),
        detail::toggle(P::freeze, "freeze", "Freeze", false, S::resonance),
        // Each quarter's off-beat eighth lands this far through it (50% is straight). Read at each phrase's start.
        detail::vary(detail::ranged(P::swing, "swing", "Swing", 0.5f, 0.75f, 0.5f, U::percent, 1.0f, S::phrase, 0.125f),
                     0.35f),
        // Lowers each cut by a random amount: read at the start of each block of cuts.
        detail::vary(detail::amount(P::accent, "accent", "Accent", 0.0f, S::slice), 0.4f),

        // Bank 8.
        detail::perBlock(detail::ranged(P::subAnchor, "subAnchor", "Sub Anchor", 0.0f, 200.0f, 0.0f, U::hz, 1.0f,
                                        S::output, 100.0f)),
        // Gain drop per consecutive repeat in a block (0: flat, 100%: -6 dB per repeat).
        detail::vary(detail::amount(P::repeatDecay, "repeatDecay", "Repeat Decay", 0.0f, S::slice), 0.45f),
        detail::modSpeed(P::mod1Speed, "mod1Speed", "Mod 1 Speed"),
        detail::modSpeed(P::mod2Speed, "mod2Speed", "Mod 2 Speed"),
        // The chance a cut plays backwards: in Live a repeat only, in Studio a block's first cut too.
        detail::vary(detail::amount(P::reverse, "reverse", "Reverse", 0.0f, S::output), 0.35f),
        detail::toggle(P::crusher, "crusher", "Crusher", false, S::glitch),
        detail::toggle(P::comb, "comb", "Comb", false, S::glitch),
        // Tape stops: 0 stops every four bars, 4 every beat.
        detail::vary(
            detail::ranged(P::tapeDensity, "tapeDensity", "Stops", 0.0f, 4.0f, 0.0f, U::none, 1.0f, S::tape, 2.0f),
            0.5f),

        // setup preferences.
        detail::setup(detail::choice(P::quantize, "quantize", "Quantize", choices::quantize, 0, S::phrase)),
        // Every cut on even divisions of the beat: a procedure plays no triplets.
        detail::setup(detail::toggle(P::straight, "straight", "Straight", false, S::phrase)),
        detail::setup(detail::choice(P::sliceCurve, "sliceCurve", "Fade Curve", choices::sliceCurve, 0, S::slice)),
        detail::setup(detail::toggle(P::limiter, "limiter", "Limiter", false, S::output)),
        // Studio: 500 ms of look-ahead, so a cut can start on the input's attack or play backwards.
        detail::setup(detail::choice(P::mode, "mode", "Mode", choices::mode, 0, S::output)),
        detail::setup(detail::toggle(P::attackAlign, "attackAlign", "Attack Align", false, S::output)),
        detail::setup(detail::ranged(P::attackThreshold, "attackThreshold", "Threshold", 3.0f, 24.0f, 6.0f, U::dB, 1.0f,
                                     S::output)),

        // The crusher (bits and sample-and-hold rate swept across each block between two random settings) and the
        // comb (a delay swept the same way).
        detail::setup(detail::ranged(P::bitsMin, "bitsMin", "Bits Low", 1.0f, 32.0f, 32.0f, U::none, 1.0f, S::glitch)),
        detail::setup(detail::ranged(P::bitsMax, "bitsMax", "Bits High", 1.0f, 32.0f, 32.0f, U::none, 1.0f, S::glitch)),
        detail::setup(
            detail::ranged(P::rateMin, "rateMin", "Rate Low", 100.0f, 192000.0f, 192000.0f, U::hz, 0.0f, S::glitch)),
        detail::setup(
            detail::ranged(P::rateMax, "rateMax", "Rate High", 100.0f, 192000.0f, 192000.0f, U::hz, 0.0f, S::glitch)),
        detail::setup(detail::choice(P::combType, "combType", "Comb Type", choices::combType, 0, S::glitch)),
        detail::setup(
            detail::ranged(P::combFeedback, "combFeedback", "Feedback", 0.0f, 0.9f, 0.5f, U::percent, 1.0f, S::glitch)),
        detail::setup(
            detail::ranged(P::delayMin, "delayMin", "Delay Low", 1.0f, 50.0f, 10.0f, U::ms, 1.0f, S::glitch, 20.0f)),
        detail::setup(
            detail::ranged(P::delayMax, "delayMax", "Delay High", 1.0f, 50.0f, 10.0f, U::ms, 1.0f, S::glitch, 20.0f)),

        // Impact: a filter, a drive and a transient shaper on each cut, struck by the cut's envelope.
        detail::setup(detail::toggle(P::filterOn, "filterOn", "Filter", false, S::impact)),
        detail::setup(detail::choice(P::filterType, "filterType", "Filter Type", choices::filterType, 0, S::impact)),
        detail::setup(detail::amount(P::filterChance, "filterChance", "Filter Chance", 1.0f, S::impact)),
        // In octaves.
        detail::setup(
            detail::ranged(P::filterEnv, "filterEnv", "Envelope", -6.0f, 6.0f, 0.0f, U::none, 1.0f, S::impact, 3.0f)),
        detail::setup(
            detail::ranged(P::filterRepeat, "filterRepeat", "Repeat", -4.0f, 4.0f, 0.0f, U::none, 1.0f, S::impact)),
        detail::setup(detail::amount(P::filterMix, "filterMix", "Filter Mix", 1.0f, S::impact)),
        // Suction: both band edges close in on the cutoff (0 leaves 30 Hz-18 kHz open).
        detail::setup(
            detail::ranged(P::squeeze, "squeeze", "Squeeze", 0.0f, 0.85f, 0.425f, U::percent, 1.0f, S::impact)),
        // Sweep: the tuned tail each roll strikes, its level and its decay to -60 dB.
        detail::setup(detail::amount(P::tailLevel, "tailLevel", "Tail", 0.0f, S::impact)),
        detail::setup(
            detail::ranged(P::tailDecay, "tailDecay", "Tail Decay", 50.0f, 2000.0f, 600.0f, U::ms, 0.0f, S::impact)),
        detail::setup(detail::toggle(P::driveOn, "driveOn", "Drive On", false, S::impact)),
        detail::setup(detail::choice(P::driveMode, "driveMode", "Drive Mode", choices::driveMode, 0, S::impact)),
        detail::setup(detail::amount(P::driveChance, "driveChance", "Drive Chance", 1.0f, S::impact)),
        detail::setup(
            detail::ranged(P::driveEnv, "driveEnv", "Drive Env", -24.0f, 24.0f, 0.0f, U::dB, 1.0f, S::impact)),
        detail::setup(
            detail::ranged(P::driveRepeat, "driveRepeat", "Drive Repeat", -24.0f, 24.0f, 0.0f, U::dB, 1.0f, S::impact)),
        detail::setup(detail::amount(P::driveMix, "driveMix", "Drive Mix", 1.0f, S::impact)),
        detail::setup(detail::toggle(P::transientOn, "transientOn", "Transient", false, S::impact)),
        detail::setup(detail::amount(P::transientChance, "transientChance", "Transient Chance", 1.0f, S::impact)),
        detail::setup(detail::ranged(P::transientAttack, "transientAttack", "Impact Attack", -18.0f, 18.0f, 0.0f, U::dB,
                                     1.0f, S::impact)),
        detail::setup(detail::ranged(P::transientSustain, "transientSustain", "Sustain", -18.0f, 18.0f, 0.0f, U::dB,
                                     1.0f, S::impact)),
        detail::setup(detail::ranged(P::transientTime, "transientTime", "Response", 10.0f, 200.0f, 40.0f, U::ms, 0.0f,
                                     S::impact)),
        detail::setup(detail::amount(P::transientMix, "transientMix", "Transient Mix", 1.0f, S::impact)),
        detail::setup(
            detail::ranged(P::impactAttack, "impactAttack", "Mod Attack", 0.0f, 25.0f, 1.0f, U::ms, 1.0f, S::impact)),
        // The modulation envelope's decay to -60 dB.
        detail::setup(
            detail::ranged(P::impactDecay, "impactDecay", "Mod Decay", 5.0f, 1000.0f, 80.0f, U::ms, 0.0f, S::impact)),

        // Grain effect, Tape cutting mode, and the ring / frequency shift (Glitch).
        detail::vary(detail::setup(detail::amount(P::grainActivity, "grainActivity", "Grain Activity", 0.5f, S::grain)),
                     0.5f),
        detail::vary(detail::setup(detail::ranged(P::grainSize, "grainSize", "Size", 10.0f, 160.0f, 40.0f, U::ms, 0.0f,
                                                  S::grain, 1.0f)),
                     0.45f),
        detail::vary(detail::setup(detail::ranged(P::grainDensity, "grainDensity", "Density", 0.5f, 4.0f, 2.0f,
                                                  U::ratio, 0.0f, S::grain, 1.0f)),
                     0.45f),
        detail::vary(detail::setup(detail::ranged(P::grainSpread, "grainSpread", "Spread", 0.0f, 250.0f, 40.0f, U::ms,
                                                  1.0f, S::grain)),
                     0.45f),
        detail::vary(detail::setup(detail::ranged(P::grainPitch, "grainPitch", "Pitch Spread", 0.0f, 1200.0f, 300.0f,
                                                  U::cents, 1.0f, S::grain)),
                     0.35f),
        detail::vary(detail::setup(detail::amount(P::grainPan, "grainPan", "Pan Spread", 0.3f, S::grain)), 0.4f),
        detail::setup(detail::choice(P::tapeLayout, "tapeLayout", "Tape", choices::tapeLayout, 2, S::tape)),
        detail::vary(detail::setup(detail::ranged(P::tapeStart, "tapeStart", "Start Speed", 0.0f, 1.0f, 1.0f, U::ratio,
                                                  1.0f, S::tape)),
                     0.4f),
        detail::vary(detail::setup(
                         detail::ranged(P::tapeEnd, "tapeEnd", "End Speed", 0.0f, 1.0f, 0.0f, U::ratio, 1.0f, S::tape)),
                     0.4f),
        detail::setup(detail::choice(P::tapeCurve, "tapeCurve", "Tape Curve", choices::tapeCurve, 1, S::tape)),
        detail::vary(detail::setup(detail::choice(P::tapeCycle, "tapeCycle", "Cycle", choices::beats, 1, S::tape)),
                     0.35f),
        detail::setup(detail::toggle(P::tapeAlternate, "tapeAlternate", "Alternate", false, S::tape)),
        detail::vary(detail::setup(detail::choice(P::tapeStop, "tapeStop", "Stop", choices::beats, 1, S::tape)), 0.35f),
        detail::setup(detail::toggle(P::shiftOn, "shiftOn", "Shift On", false, S::glitch)),
        detail::setup(detail::choice(P::shiftMode, "shiftMode", "Shift Mode", choices::shiftMode, 0, S::glitch)),
        detail::setup(detail::amount(P::shiftChance, "shiftChance", "Shift Chance", 1.0f, S::glitch)),
        detail::setup(detail::ranged(P::shiftEnv, "shiftEnv", "Shift Env", -2000.0f, 2000.0f, 0.0f, U::hz, 1.0f,
                                     S::glitch, 500.0f)),
        detail::setup(detail::ranged(P::shiftRepeat, "shiftRepeat", "Shift Repeat", -2000.0f, 2000.0f, 0.0f, U::hz,
                                     1.0f, S::glitch, 500.0f)),
        detail::setup(detail::amount(P::shiftMix, "shiftMix", "Shift Mix", 1.0f, S::glitch)),

        // Resonance: four tuned voices struck by the cuts, and the spectral freeze and smear.
        detail::setup(detail::toggle(P::resonatorOn, "resonatorOn", "Resonator", false, S::resonance)),
        detail::setup(detail::ranged(P::resonatorRoot, "resonatorRoot", "Root", 40.0f, 800.0f, 110.0f, U::hz, 0.0f,
                                     S::resonance, 1.0f)),
        detail::setup(detail::ranged(P::resonatorDecay, "resonatorDecay", "Decay", 40.0f, 5000.0f, 500.0f, U::ms, 0.0f,
                                     S::resonance)),
        detail::setup(detail::ranged(P::resonatorExcite, "resonatorExcite", "Excite", -12.0f, 12.0f, 0.0f, U::dB, 1.0f,
                                     S::resonance)),
        detail::setup(detail::whole(P::interval1, "interval1", "Voice 1", -12.0f, 24.0f, 0.0f, U::semitones,
                                    S::resonance, 12.0f)),
        detail::setup(detail::whole(P::interval2, "interval2", "Voice 2", -12.0f, 24.0f, 7.0f, U::semitones,
                                    S::resonance, 12.0f)),
        detail::setup(detail::whole(P::interval3, "interval3", "Voice 3", -12.0f, 24.0f, 12.0f, U::semitones,
                                    S::resonance, 12.0f)),
        detail::setup(detail::whole(P::interval4, "interval4", "Voice 4", -12.0f, 24.0f, 19.0f, U::semitones,
                                    S::resonance, 12.0f)),
        detail::setup(detail::amount(P::weight1, "weight1", "Level 1", 1.0f, S::resonance)),
        detail::setup(detail::amount(P::weight2, "weight2", "Level 2", 1.0f, S::resonance)),
        detail::setup(detail::amount(P::weight3, "weight3", "Level 3", 1.0f, S::resonance)),
        detail::setup(detail::amount(P::weight4, "weight4", "Level 4", 1.0f, S::resonance)),
        detail::setup(detail::choice(P::effectOrder, "effectOrder", "Order", choices::effectOrder, 0, S::resonance)),
        // The spectral engine adds its FFT's latency; Freeze holds the spectrum, Smear blurs it over time.
        detail::setup(detail::toggle(P::spectral, "spectral", "Spectral", false, S::resonance)),
        detail::setup(detail::perBlock(
            detail::ranged(P::smear, "smear", "Smear", 0.0f, 2000.0f, 0.0f, U::ms, 2.0f, S::resonance, 500.0f))),
        detail::setup(
            detail::perBlock(detail::amount(P::spectralMix, "spectralMix", "Spectral Mix", 1.0f, S::resonance))),
    };
    const ParamSpec performance[] = {
        detail::setup(detail::choice(P::gesture, "gesture", "Gesture", choices::gestures, 0, S::phrase)),
        detail::setup(detail::unrouted(detail::whole(P::pin1, "pin1", "Pin 1.2", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(detail::unrouted(detail::whole(P::pin2, "pin2", "Pin 1.3", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(detail::unrouted(detail::whole(P::pin3, "pin3", "Pin 1.4", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(detail::unrouted(detail::whole(P::pin4, "pin4", "Pin 2.2", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(detail::unrouted(detail::whole(P::pin5, "pin5", "Pin 2.3", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(detail::unrouted(detail::whole(P::pin6, "pin6", "Pin 2.4", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(detail::unrouted(detail::whole(P::pin7, "pin7", "Pin 3.2", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(detail::unrouted(detail::whole(P::pin8, "pin8", "Pin 3.3", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(detail::unrouted(detail::whole(P::pin9, "pin9", "Pin 3.4", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(
            detail::unrouted(detail::whole(P::pin10, "pin10", "Pin 4.2", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(
            detail::unrouted(detail::whole(P::pin11, "pin11", "Pin 4.3", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(
            detail::unrouted(detail::whole(P::pin12, "pin12", "Pin 4.4", 0, kLastPin, 0, U::none, S::phrase))),
        detail::setup(detail::amount(P::flipChance, "flipChance", "Flip Chance", .62f, S::phrase)),
        detail::setup(detail::amount(P::flipEnd, "flipEnd", "Flip End Bias", .70f, S::phrase)),
        detail::setup(detail::amount(P::flipPattern, "flipPattern", "Flip Pattern", .58f, S::phrase)),
        detail::setup(detail::amount(P::flipReach, "flipReach", "Flip Reach", .60f, S::phrase)),
        detail::setup(detail::perBlock(detail::amount(P::samplerMix, "samplerMix", "Sampler Mix", 0.f, S::glitch))),
        detail::setup(detail::perBlock(detail::ranged(P::samplerClock, "samplerClock", "Sampler Clock", 8000.f, 48000.f,
                                                      24000.f, U::hz, 1.f, S::glitch))),
        detail::setup(detail::perBlock(detail::amount(P::grainMix, "grainMix", "Grain Mix", 0.f, S::grain))),
        detail::setup(detail::amount(P::spliceChance, "spliceChance", "Splice Chance", .6f, S::tape)),
        detail::setup(detail::amount(P::spliceEnd, "spliceEnd", "Splice End Bias", .72f, S::tape)),
        detail::setup(detail::amount(P::splicePattern, "splicePattern", "Splice Rhythm", .42f, S::tape)),
        detail::setup(detail::amount(P::spliceBrake, "spliceBrake", "Splice Brake", .55f, S::tape)),
        detail::setup(detail::toggle(P::glitchBypass, "glitchBypass", "Glitch Bypass", false, S::glitch)),
        detail::setup(
            detail::choice(P::returnGesture, "returnGesture", "Last Gesture", choices::gestures, 0, S::phrase)),
        detail::setup(detail::toggle(P::playerLocal, "playerLocal", "Independent Pads", false, S::phrase)),
        detail::setup(detail::amount(P::playerChance, "playerChance", "Player Chance", .50f, S::phrase)),
        detail::setup(detail::amount(P::playerEnd, "playerEnd", "Player End Bias", .72f, S::phrase)),
        detail::setup(detail::amount(P::playerX, "playerX", "Player Shape X", .59f, S::phrase)),
        detail::setup(detail::amount(P::playerY, "playerY", "Player Shape Y", .79f, S::phrase)),
        detail::setup(detail::toggle(P::padMode, "padMode", "Pads", false, S::phrase)),
        detail::setup(detail::choice(P::padClock, "padClock", "Pad Timing", choices::padClock, 0, S::phrase)),
        detail::setup(detail::choice(P::padTrigger, "padTrigger", "Pad Trigger", choices::padTrigger, 0, S::phrase)),
        detail::setup(detail::choice(P::padLaunch, "padLaunch", "Pad Launch", choices::padTimes, 0, S::phrase)),
        detail::setup(detail::choice(P::padRelease, "padRelease", "Pad Release", choices::padTimes, 0, S::phrase)),
        detail::setup(detail::choice(P::padProtect, "padProtect", "Keep Beats", choices::padProtect, 0, S::phrase)),
        detail::setup(detail::choice(P::padDefault, "padDefault", "Auto Pad", choices::padNumbers, 0, S::phrase)),
        detail::setup(detail::choice(P::padLength, "padLength", "Pad Length", choices::padLengths, 2, S::phrase)),
        detail::setup(detail::perBlock(detail::amount(P::padDepth, "padDepth", "Pad Depth", 1.0f, S::phrase, 1.f))),
        detail::setup(detail::perBlock(detail::amount(P::padGate, "padGate", "Pad Gate", 1.0f, S::phrase, 1.f))),
        detail::setup(detail::perBlock(
            detail::ranged(P::padPitch, "padPitch", "Pad Tune", -12, 12, 0, U::semitones, 1, S::phrase, 12))),
        detail::setup(detail::perBlock(detail::amount(P::padScatter, "padScatter", "Scatter", 0.0f, S::phrase, 1.f))),
        detail::setup(detail::perBlock(detail::amount(P::padGroove, "padGroove", "Groove", 1.0f, S::phrase, 1.f))),
        detail::setup(
            detail::perBlock(detail::amount(P::padStretch, "padStretch", "Pad Stretch", .5f, S::phrase, 1.f))),
        detail::setup(detail::perBlock(detail::amount(P::padDecay, "padDecay", "Pad Decay", 0.0f, S::phrase, 1.f))),
        detail::setup(detail::unrouted(
            detail::whole(P::syncSamples, "syncSamples", "Input Offset", -24000, 24000, 0, U::none, S::phrase))),
        detail::setup(detail::choice(P::padMove1, "padMove1", "Pad 1 Move", choices::padMoves, 0, S::phrase)),
        detail::setup(detail::unrouted(
            detail::whole(P::padMask1, "padMask1", "Pad 1 Steps", 0, 65535, 65535, U::none, S::phrase))),
        detail::setup(detail::choice(P::padMove2, "padMove2", "Pad 2 Move", choices::padMoves, 1, S::phrase)),
        detail::setup(detail::unrouted(
            detail::whole(P::padMask2, "padMask2", "Pad 2 Steps", 0, 65535, 65535, U::none, S::phrase))),
        detail::setup(detail::choice(P::padMove3, "padMove3", "Pad 3 Move", choices::padMoves, 2, S::phrase)),
        detail::setup(detail::unrouted(
            detail::whole(P::padMask3, "padMask3", "Pad 3 Steps", 0, 65535, 65535, U::none, S::phrase))),
        detail::setup(detail::choice(P::padMove4, "padMove4", "Pad 4 Move", choices::padMoves, 3, S::phrase)),
        detail::setup(detail::unrouted(
            detail::whole(P::padMask4, "padMask4", "Pad 4 Steps", 0, 65535, 65535, U::none, S::phrase))),
        detail::setup(detail::choice(P::padMove5, "padMove5", "Pad 5 Move", choices::padMoves, 4, S::phrase)),
        detail::setup(detail::unrouted(
            detail::whole(P::padMask5, "padMask5", "Pad 5 Steps", 0, 65535, 65535, U::none, S::phrase))),
        detail::setup(detail::choice(P::padMove6, "padMove6", "Pad 6 Move", choices::padMoves, 5, S::phrase)),
        detail::setup(detail::unrouted(
            detail::whole(P::padMask6, "padMask6", "Pad 6 Steps", 0, 65535, 65535, U::none, S::phrase))),
        detail::setup(detail::choice(P::padMove7, "padMove7", "Pad 7 Move", choices::padMoves, 6, S::phrase)),
        detail::setup(detail::unrouted(
            detail::whole(P::padMask7, "padMask7", "Pad 7 Steps", 0, 65535, 65535, U::none, S::phrase))),
        detail::setup(detail::choice(P::padMove8, "padMove8", "Pad 8 Move", choices::padMoves, 7, S::phrase)),
        detail::setup(detail::unrouted(
            detail::whole(P::padMask8, "padMask8", "Pad 8 Steps", 0, 65535, 65535, U::none, S::phrase))),
        detail::setup(detail::choice(P::flipHits, "flipHits", "Flip Hits", choices::flipHits, 1, S::phrase)),
        detail::setup(detail::amount(P::cutGroove, "cutGroove", "Cut Groove", 0.0f, S::phrase, 1.f)),
        detail::setup(detail::amount(P::humanise, "humanise", "Humanise", 0.0f, S::phrase, 1.f)),
        detail::setup(detail::choice(P::pitchMode, "pitchMode", "Pitch Mode", choices::pitchMode, 0, S::slice)),
        detail::hinted(2, detail::setup(detail::toggle(P::midiNotes, "midiNotes", "MIDI Notes", false, S::phrase))),
    };
    return hba::core::joinRows(
        std::to_array(fixed),
        // Mod 1: a bar's sine; Mod 2: a four-bar rise. Neither moves anything until a route reaches for it.
        detail::lane(0, {.on = 1.0f, .rate = 5}), detail::lane(1, {.on = 1.0f, .rate = 3, .shape = 2}),
        std::to_array(performance));
}
} // namespace detail

inline constexpr auto kParamSpecs = hba::core::hostTable(detail::makeParamTable(), {"mode", "spectral"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParamSpecs);

constexpr const ParamSpec& spec(ParamId id) noexcept {
    return kParamSpecs[std::min(static_cast<std::size_t>(id), kParamCount - 1)];
}

namespace detail {
constexpr bool inOrder() {
    for (std::size_t i = 0; i < kParamCount; ++i)
        if (static_cast<std::size_t>(kParamSpecs[i].id) != i)
            return false;
    return true;
}
constexpr int featuredCount() {
    int n = 0;
    for (const auto& s : kParamSpecs)
        n += s.featured ? 1 : 0;
    return n;
}
constexpr bool featuredFirst() {
    for (std::size_t i = 0; i < kParamCount; ++i)
        if (kParamSpecs[i].featured != (i < static_cast<std::size_t>(kFeaturedCount)))
            return false;
    return true;
}
constexpr bool defaultsInRange() {
    for (const auto& s : kParamSpecs)
        if (s.def < s.min || s.def > s.max || s.min > s.max)
            return false;
    return true;
}
constexpr bool keysUnique() {
    for (std::size_t i = 0; i < kParamCount; ++i)
        for (std::size_t j = i + 1; j < kParamCount; ++j)
            if (kParamSpecs[i].key == kParamSpecs[j].key)
                return false;
    return true;
}
} // namespace detail
static_assert(detail::inOrder(), "kParamSpecs must list the parameters in ParamId order");
static_assert(detail::featuredCount() == kFeaturedCount, "featured bank size differs from the table");
static_assert(detail::featuredFirst(), "the featured parameters come first, in whole banks of eight");
static_assert(kFeaturedCount % 8 == 0, "whole banks of eight for Push, at most 64");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7,
              "the macros are host parameters 0..7");
static_assert(detail::defaultsInRange(), "every default inside its range");
static_assert(detail::keysUnique(), "parameter keys are unique");
static_assert(modParam(1, ModField::swing) == ParamId::mod2Swing && modParam(0, ModField::on) == ParamId::mod1On &&
              modParam(1, ModField::speed) == ParamId::mod2Speed && modParam(0, ModField::swing) == ParamId::mod1Swing);

// A value held to its parameter's range (a choice or toggle to a whole index; a whole number rounded).
constexpr float clampValue(const ParamSpec& s, float v) noexcept {
    if (!(v == v)) // NaN
        return s.def;
    const float c = std::clamp(v, s.min, s.max);
    if (s.kind != ParamKind::continuous || s.integer)
        return static_cast<float>(static_cast<int>(c + (c >= 0.0f ? 0.5f : -0.5f)));
    return c;
}

// How a parameter's value reads as text (hba/core/value_text.h): a bipolar range carries a sign; the filter's
// cutoff and the resonator's root show their note.
constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    return {s.unit, s.min < 0.0f, s.id == ParamId::filterCutoff || s.id == ParamId::resonatorRoot};
}

constexpr bool isModSpeed(ParamId id) noexcept { return id == ParamId::mod1Speed || id == ParamId::mod2Speed; }

// Played rather than set: the performer's hand on Cut and Latch. Undo and A/B leave them be.
constexpr bool isPerformanceParameter(ParamId id) noexcept { return id == ParamId::held || id == ParamId::latch; }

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
    // A whole-number parameter as the engine plays it.
    int whole(ParamId id) const noexcept HBA_NONBLOCKING { return choice(id); }
    bool flag(ParamId id) const noexcept HBA_NONBLOCKING { return real(id) >= 0.5f; }
    // Clamped to the parameter's range (a choice to a whole index).
    void set(ParamId id, float v) noexcept HBA_NONBLOCKING {
        values[static_cast<std::size_t>(id)] = clampValue(spec(id), v);
    }
    bool operator==(const Params&) const = default;
};

std::optional<ParamId> findParam(std::string_view key);

// "2.40 kHz D7", "22%", "27.6 ms", "-3.0 dB", "+7 st", "x1.5", "3" (a whole number), "+1.5 oct" (the filter's
// envelope and repeat), "Off" (Sub Anchor below 40 Hz), a choice's name, "On".
std::string formatValue(const ParamSpec& s, float real);
// A typed value, read the way formatValue writes it (and the shared forms: "2.4k", "0.5 s", "-3 dB", "x2", a note
// name for the cutoff and the root, a choice's name, "on"/"off"). Clamped to the range; nothing if unreadable.
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace lc
