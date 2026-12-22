// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The parameter table. The engine's Params, the plugin's host parameters, the interface's labels and the
// modulation destinations all derive from it, so a parameter is defined exactly once.
//
// Conventions (the studio kit's): a "%" value is stored 0..1 (or -1..1) and shown x100; `skew` maps the
// normalised position as real = min + span * norm^skew, with 0 meaning logarithmic; frequencies and times
// that span decades are logarithmic; phases are degrees and wrap. Every continuous parameter is a modulation
// destination unless its `mod` says none, with its scale, reach and the moment the engine reads it.
#pragma once

#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace dt {

inline constexpr int kScopePoints = 256;
// The time the scopes cover after a hit: the live capture, the phase search and the picture all share it.
inline constexpr double kScopeWindowSec = 0.180;
inline constexpr int kKitSlots = 4;
inline constexpr int kMaxSeqSteps = 32;
inline constexpr int kMacroCount = 8;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, choice, toggle };
enum class CoreTopology : std::uint8_t { sine = 0, twinT = 1, harmonic = 2, membrane = 3 };
enum class BeaterType : std::uint8_t { felt = 0, wood = 1, plastic = 2, leather = 3, metal = 4, dirac = 5 };
enum class NoiseMode : std::uint8_t { lp = 0, bp = 1, hp = 2 };
// Kick Stencil's twelve shaper choices, in their menu order. Eleven play a shared hba::dsp::ShaperModel through
// ADAA2 (see dt/shaper.h); Asym is Kick Stencil's own drive-dependent bias curve.
enum class ShaperType : std::uint8_t {
    tube = 0,
    tape = 1,
    soft = 2,
    hard = 3,
    fold = 4,
    asym = 5,
    parabolic = 6,
    asymSoft = 7,
    asymTube = 8,
    wrap = 9,
    rectifier = 10,
    bounce = 11,
};
enum class KeyTrackMode : std::uint8_t { kit = 0, chromatic = 1 };
enum class ChokeMode : std::uint8_t { mono = 0, splitSub = 1, poly4 = 2 };
enum class HeadroomMode : std::uint8_t { zero = 0, schroeder = 1, peakMin = 2 };
enum class RefBassMode : std::uint8_t { off = 0, dnb172 = 1, half140 = 2, tech132 = 3, sustained = 4 };
// What the LFO's mode choices are, in order (the shared lane modes without 1-Shot).
enum class LfoMode : std::uint8_t { sync = 0, retrig = 1, freeRun = 2, freeRetrig = 3 };

// Where a parameter lives: the editor's pages, and the destination groups (Core / Impact / Shape / Master).
enum class Section : std::uint8_t { macro, core, impact, shape, master, compose, modulators, setup };

enum class ParamId : std::uint8_t {
    // The eight assignable macros come first: hosts and controllers (Push, Live's device bank) map a
    // plugin's first eight parameters to their first bank.
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // The kick's main moves (Kick Stencil 1.x's "hero macros"), now ordinary parameters and destinations.
    tuneHz,
    punchAmt,
    lengthMs,
    clickAmt,
    drive,
    tight,
    force,

    coreTopology,
    startPhase,
    harm2,
    harm3,
    harm4,
    harm5,
    harm6,
    harmTilt,
    tension,
    cavityHz,
    cavityQ,
    pitchDepth,

    beaterType,
    beaterHard,
    beaterTone,
    fmDepth,
    fmRatio,
    fmDecayMs,
    noiseMode,
    noiseLevel,
    noiseHz,
    noiseQ,
    noiseDecayMs,
    clickWavMix,

    subLevel,
    bodyLevel,
    clickLevel,
    envAttack,
    envPunch,
    envTail,
    shaperType,
    shaperGlue,
    boxCutHz,
    boxCutDb,
    boxZeroPhase,
    airWidth,

    phaseRotate,
    disperseAmt,
    disperseHz,
    outputDb,
    ceilingDb,
    limitOn,
    humanize,

    activeSlot,
    slotMorph,
    seqRun,
    seqSteps,
    seqRate,
    seqSwing,

    // Setup (non-automatable)
    keyTrack,
    chokeMode,
    zeroCross,
    headroomMode,
    quality,
    refBassMode,

    // Modulators: two one-shot drawn envelopes restarted per hit, and one LFO.
    env1Time,
    env1Depth,
    env2Time,
    env2Depth,
    lfoRate,
    lfoHz,
    lfoMode,
    lfoShape,
    lfoPhase,
    lfoDepth,

    count
};

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);

constexpr ParamId macroParam(int macro) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + macro);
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
    // toggle is never a destination), how far at full depth (0: two octaves on a log scale, else half the
    // range), and when the engine reads it.
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::sample;
    Section section = Section::core;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 4> coreTopology{"Sine", "Twin-T", "Harmonic", "Membrane"};
inline constexpr std::array<std::string_view, 6> beaterType{"Felt", "Wood", "Plastic", "Leather", "Metal", "Dirac"};
inline constexpr std::array<std::string_view, 3> noiseMode{"LP", "BP", "HP"};
inline constexpr std::array<std::string_view, 12> shaperType{
    "Tube",      "Tape",     "Soft",     "Hard",         "Fold",      "Asym",
    "Parabolic", "Asym 7:1", "Asym 4:1", "Digital Wrap", "Rectifier", "Soft Bounce",
};
inline constexpr std::array<std::string_view, 4> activeSlot{"A \xc2\xb7 Main", "B \xc2\xb7 Ghost", "C \xc2\xb7 Double",
                                                            "D \xc2\xb7 Sub"};
inline constexpr std::array<std::string_view, 2> seqSteps{"16", "32"};
inline constexpr std::array<std::string_view, 3> seqRate{"1/16", "1/16T", "1/32"};
inline constexpr std::array<std::string_view, 2> keyTrack{"Kit", "Chromatic"};
inline constexpr std::array<std::string_view, 3> chokeMode{"Mono", "Split Sub", "Poly 4"};
inline constexpr std::array<std::string_view, 3> headroomMode{"Zero", "Schroeder", "Peak-Min"};
// The oversampling factor the shaper runs at, at every host rate.
inline constexpr std::array<std::string_view, 3> quality{"4\xc3\x97", "8\xc3\x97", "16\xc3\x97"};
inline constexpr std::array<std::string_view, 5> refBassMode{"Off", "172 DnB", "140 Half", "132 Tech", "Sustained"};
inline constexpr auto& lfoRate = hba::dsp::kLaneRateLabels;
inline constexpr std::array<std::string_view, 4> lfoMode{"Sync", "Retrig", "Free", "Free R"};
// LaneWaveform order: "Custom" plays the LFO's drawn curve, "Drift" a smooth random walk.
inline constexpr std::array<std::string_view, 8> lfoShape{"Sine",   "Triangle", "Ramp up", "Ramp down",
                                                          "Square", "Steps",    "Custom",  "Drift"};
} // namespace choices

inline constexpr std::array<int, 3> kQualityFactors{4, 8, 16};
// One-shot WAV bounces always run the shaper at this factor.
inline constexpr int kBounceOversampling = 16;
// Quarter notes per LFO cycle for each rate choice.
inline constexpr auto& kLfoRateQuarters = hba::dsp::kLaneRateQuarters;

namespace detail {
constexpr ParamSpec amount(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                           ModTiming timing = ModTiming::sample) {
    return {
        .id = id, .key = key, .name = name, .def = def, .unit = Unit::percent, .timing = timing, .section = section};
}
constexpr ParamSpec bipolar(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                            ModTiming timing = ModTiming::sample) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = -1.0f,
            .def = def,
            .unit = Unit::percent,
            .timing = timing,
            .section = section};
}
constexpr ParamSpec ranged(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                           Unit unit, float skew, Section section, ModTiming timing = ModTiming::sample,
                           float reach = 0.0f) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = min,
            .max = max,
            .def = def,
            .unit = unit,
            .skew = skew,
            .modReach = reach,
            .timing = timing,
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
    s.mod = ModScale::none;
    return s;
}
constexpr ParamSpec unrouted(ParamSpec s) {
    s.mod = ModScale::none;
    return s;
}
constexpr ParamSpec macro(ParamId id, std::string_view key, std::string_view name) {
    return unrouted(amount(id, key, name, 0.0f, Section::macro));
}
constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}
} // namespace detail

namespace detail {
// Mutate (detail::mutates) varies the punch, click, drive, H2 and H3, beater tone, FM ratio and disperser. It leaves
// alone the tune, the layers' levels, the output, ceiling and limiter, headroom, the slots, the sequencer and Quality.
// Timing: `hit` is read when a voice starts, `sample` every sample
// per voice, `block` by the shared bus after the voices (following the newest voice's sources).
constexpr std::array<ParamSpec, kParamCount> makeParamTable() {
    using P = ParamId;
    using S = Section;
    using T = ModTiming;
    return {{
        detail::macro(P::macro1, "macro1", "Macro 1"),
        detail::macro(P::macro2, "macro2", "Macro 2"),
        detail::macro(P::macro3, "macro3", "Macro 3"),
        detail::macro(P::macro4, "macro4", "Macro 4"),
        detail::macro(P::macro5, "macro5", "Macro 5"),
        detail::macro(P::macro6, "macro6", "Macro 6"),
        detail::macro(P::macro7, "macro7", "Macro 7"),
        detail::macro(P::macro8, "macro8", "Macro 8"),

        // Tune: the base pitch the sweep ends on (Kit mode), one octave at full depth.
        detail::ranged(P::tuneHz, "tuneHz", "Tune", 28.0f, 120.0f, 52.0f, Unit::hz, 0.0f, S::core, T::hit, 1.0f),
        // Punch: how far the pitch sweep starts above Tune, with Pitch depth.
        detail::mutates(0.32f, detail::amount(P::punchAmt, "punchAmt", "Punch", 0.62f, S::core, T::hit)),
        // Length: the hit's length before Tight, the kit slot and Zero-X.
        detail::ranged(P::lengthMs, "lengthMs", "Length", 45.0f, 900.0f, 145.0f, Unit::ms, 0.0f, S::core, T::hit),
        // Click: the impact layer's level in each voice.
        detail::mutates(0.40f, detail::amount(P::clickAmt, "clickAmt", "Click", 0.48f, S::impact)),
        detail::mutates(0.32f, detail::amount(P::drive, "drive", "Drive", 0.36f, S::shape, T::block)),
        // Tight: shortens the hit (x(1 - 0.42 tight)) and deepens the box cut (+2.5 dB x tight).
        detail::amount(P::tight, "tight", "Tight", 0.35f, S::shape, T::hit),
        // Force: how hard the kick is struck. Scales the pitch sweep, the Twin-T's strike and the impact layer;
        // 100% is a full-velocity hit, and the default Velocity route lowers it for softer ones. A full-depth
        // route moves it across its whole range.
        detail::ranged(P::force, "force", "Force", 0.0f, 1.0f, 1.0f, Unit::percent, 1.0f, S::core, T::hit, 1.0f),

        detail::choice(P::coreTopology, "coreTopology", "Core", choices::coreTopology, 2, S::core),
        detail::ranged(P::startPhase, "startPhase", "Start phase", 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f, S::core,
                       T::hit),
        detail::mutates(0.30f, detail::amount(P::harm2, "harm2", "H2", 0.34f, S::core)),
        detail::mutates(0.24f, detail::amount(P::harm3, "harm3", "H3", 0.22f, S::core)),
        detail::amount(P::harm4, "harm4", "H4", 0.12f, S::core),
        detail::amount(P::harm5, "harm5", "H5", 0.06f, S::core),
        detail::amount(P::harm6, "harm6", "H6", 0.03f, S::core),
        detail::amount(P::harmTilt, "harmTilt", "Tilt", 0.68f, S::core),
        detail::amount(P::tension, "tension", "Tension", 0.32f, S::core),
        detail::ranged(P::cavityHz, "cavityHz", "Cavity tune", 45.0f, 180.0f, 74.0f, Unit::hz, 0.0f, S::core, T::sample,
                       1.0f),
        detail::amount(P::cavityQ, "cavityQ", "Cavity", 0.26f, S::core),
        detail::amount(P::pitchDepth, "pitchDepth", "Pitch depth", 0.65f, S::core, T::hit),

        detail::choice(P::beaterType, "beaterType", "Beater", choices::beaterType, 1, S::impact),
        detail::amount(P::beaterHard, "beaterHard", "Hardness", 0.58f, S::impact),
        // The beater's low-pass at a full-velocity hit (the default Velocity route lowers it an octave at the
        // softest).
        detail::mutates(0.14f, detail::ranged(P::beaterTone, "beaterTone", "Beater tone", 250.0f, 16000.0f, 4160.0f,
                                              Unit::hz, 0.0f, S::impact)),
        detail::amount(P::fmDepth, "fmDepth", "FM depth", 0.30f, S::impact),
        detail::mutates(0.24f, detail::ranged(P::fmRatio, "fmRatio", "FM ratio", 0.5f, 8.0f, 2.35f, Unit::ratio, 0.0f,
                                              S::impact, T::sample, 1.0f)),
        // Decay times are the time to -60 dB (each layer stops there, or at the hit's end). The ranges hold every
        // 1.x time constant (FM 2..65 ms, noise 3..120 ms) carried to its time.
        detail::ranged(P::fmDecayMs, "fmDecayMs", "FM decay", 10.0f, 500.0f, 75.985f, Unit::ms, 0.0f, S::impact),
        detail::choice(P::noiseMode, "noiseMode", "Noise mode", choices::noiseMode, 1, S::impact),
        detail::amount(P::noiseLevel, "noiseLevel", "Noise", 0.24f, S::impact),
        // The noise filter at a full-velocity hit (the default Velocity route lowers it at softer ones).
        detail::ranged(P::noiseHz, "noiseHz", "Noise tone", 400.0f, 16000.0f, 5280.0f, Unit::hz, 0.0f, S::impact),
        detail::amount(P::noiseQ, "noiseQ", "Noise Q", 0.35f, S::impact),
        detail::ranged(P::noiseDecayMs, "noiseDecayMs", "Noise decay", 10.0f, 1000.0f, 110.524f, Unit::ms, 0.0f,
                       S::impact),
        detail::amount(P::clickWavMix, "clickWavMix", "Sample", 0.0f, S::impact),

        detail::ranged(P::subLevel, "subLevel", "Sub", 0.0f, 1.25f, 0.92f, Unit::percent, 1.0f, S::shape, T::block),
        detail::ranged(P::bodyLevel, "bodyLevel", "Body", 0.0f, 1.25f, 0.86f, Unit::percent, 1.0f, S::shape, T::block),
        detail::ranged(P::clickLevel, "clickLevel", "Click band", 0.0f, 1.25f, 0.74f, Unit::percent, 1.0f, S::shape,
                       T::block),
        // The envelope's Attack, Body and Tail regions: -100..+100% is -6.5..+6.5, -5.5..+5.5 and -7..+7 dB.
        detail::bipolar(P::envAttack, "envAttack", "Shape attack", 0.18f, S::shape),
        detail::bipolar(P::envPunch, "envPunch", "Shape body", 0.15f, S::shape),
        detail::bipolar(P::envTail, "envTail", "Shape tail", 0.0f, S::shape),
        detail::choice(P::shaperType, "shaperType", "Shaper", choices::shaperType, 0, S::shape),
        detail::amount(P::shaperGlue, "shaperGlue", "Glue", 0.20f, S::shape, T::block),
        detail::ranged(P::boxCutHz, "boxCutHz", "Box tune", 180.0f, 520.0f, 310.0f, Unit::hz, 0.0f, S::shape, T::sample,
                       1.0f),
        // The box cut's depth as set; Tight adds 2.5 dB x Tight to what plays (dt/kick.h boxCutDepthDb).
        detail::ranged(P::boxCutDb, "boxCutDb", "Box cut", 0.0f, 18.0f, 3.5f, Unit::dB, 1.0f, S::shape),
        detail::toggle(P::boxZeroPhase, "boxZeroPhase", "Zero-phase box", true, S::shape),
        detail::amount(P::airWidth, "airWidth", "Air width", 0.18f, S::shape),

        detail::ranged(P::phaseRotate, "phaseRotate", "Phase rotate", 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f,
                       S::master, T::block),
        detail::mutates(0.24f, detail::amount(P::disperseAmt, "disperseAmt", "Disperser", 0.14f, S::master, T::block)),
        detail::ranged(P::disperseHz, "disperseHz", "Disperser tune", 90.0f, 1200.0f, 340.0f, Unit::hz, 0.0f, S::master,
                       T::block),
        detail::ranged(P::outputDb, "outputDb", "Output", -18.0f, 6.0f, 0.0f, Unit::dB, 1.0f, S::master, T::block),
        detail::ranged(P::ceilingDb, "ceilingDb", "Ceiling", -6.0f, 0.0f, -0.3f, Unit::dB, 1.0f, S::master, T::block),
        detail::toggle(P::limitOn, "limitOn", "Limit", true, S::master),
        detail::unrouted(detail::amount(P::humanize, "humanize", "Humanize", 0.0f, S::master, T::hit)),

        detail::choice(P::activeSlot, "activeSlot", "Slot", choices::activeSlot, 0, S::compose),
        detail::amount(P::slotMorph, "slotMorph", "Slot morph", 0.0f, S::compose, T::hit),
        detail::setup(detail::toggle(P::seqRun, "seqRun", "Sequencer", false, S::compose)),
        detail::setup(detail::choice(P::seqSteps, "seqSteps", "Steps", choices::seqSteps, 0, S::compose)),
        detail::setup(detail::choice(P::seqRate, "seqRate", "Step rate", choices::seqRate, 0, S::compose)),
        detail::unrouted(
            detail::ranged(P::seqSwing, "seqSwing", "Swing", 0.0f, 0.5f, 0.0f, Unit::percent, 1.0f, S::compose)),

        detail::setup(detail::choice(P::keyTrack, "keyTrack", "Key mode", choices::keyTrack, 0, S::setup)),
        detail::setup(detail::choice(P::chokeMode, "chokeMode", "Choke", choices::chokeMode, 0, S::setup)),
        detail::setup(detail::toggle(P::zeroCross, "zeroCross", "Zero-X", true, S::setup)),
        detail::setup(detail::choice(P::headroomMode, "headroomMode", "Headroom", choices::headroomMode, 2, S::setup)),
        detail::setup(detail::choice(P::quality, "quality", "Quality", choices::quality, 0, S::setup)),
        detail::setup(
            detail::choice(P::refBassMode, "refBassMode", "Reference sub", choices::refBassMode, 0, S::setup)),

        // Env 1 and 2: drawn one-shot curves (hba::dsp::Curve) played once from each hit over their time.
        detail::setup(detail::ranged(P::env1Time, "env1Time", "Env 1 time", 5.0f, 2000.0f, 250.0f, Unit::ms, 0.0f,
                                     S::modulators)),
        detail::unrouted(detail::bipolar(P::env1Depth, "env1Depth", "Env 1 depth", 1.0f, S::modulators)),
        detail::setup(
            detail::ranged(P::env2Time, "env2Time", "Env 2 time", 5.0f, 2000.0f, 60.0f, Unit::ms, 0.0f, S::modulators)),
        detail::unrouted(detail::bipolar(P::env2Depth, "env2Depth", "Env 2 depth", 1.0f, S::modulators)),
        // The LFO (an hba::dsp lane): a tempo-synced rate, or Hz in the Free modes.
        detail::setup(detail::choice(P::lfoRate, "lfoRate", "LFO rate", choices::lfoRate, 9, S::modulators)),
        detail::setup(detail::ranged(P::lfoHz, "lfoHz", "LFO Hz", hba::dsp::kLaneMinHz, hba::dsp::kLaneMaxHz, 4.0f,
                                     Unit::hz, 0.0f, S::modulators)),
        detail::setup(detail::choice(P::lfoMode, "lfoMode", "LFO mode", choices::lfoMode, 1, S::modulators)),
        detail::setup(detail::choice(P::lfoShape, "lfoShape", "LFO shape", choices::lfoShape, 0, S::modulators)),
        detail::setup(detail::ranged(P::lfoPhase, "lfoPhase", "LFO phase", 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f,
                                     S::modulators)),
        detail::unrouted(detail::bipolar(P::lfoDepth, "lfoDepth", "LFO depth", 1.0f, S::modulators)),
    }};
}
} // namespace detail

inline constexpr std::array<ParamSpec, kParamCount> kParamSpecs = detail::makeParamTable();

constexpr const ParamSpec& spec(ParamId id) noexcept { return kParamSpecs[static_cast<std::size_t>(id)]; }

namespace detail {
constexpr int automatableCount() {
    int n = 0;
    for (const auto& s : kParamSpecs)
        n += s.automatable ? 1 : 0;
    return n;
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
            return false; // every continuous value says what it is
        for (std::size_t j = 0; j < i; ++j)
            if (kParamSpecs[j].key == s.key || kParamSpecs[j].name == s.name)
                return false;
    }
    return true;
}
} // namespace detail
static_assert(detail::tableIsValid(), "parameter table is inconsistent (order, ranges, units, unique keys and names)");
// Ableton Live opens a plug-in with more than 64 automatable parameters to an empty device panel.
static_assert(detail::automatableCount() <= 64, "Live shows an empty device panel above 64 automatable parameters");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7 &&
                  spec(ParamId::macro8).key == "macro8" && spec(macroParam(3)).key == "macro4",
              "the eight macros are the first eight parameters");
static_assert([] {
    for (int k = 0; k < kMacroCount; ++k)
        if (!spec(macroParam(k)).automatable)
            return false;
    return true;
}());
static_assert(spec(ParamId::quality).choices.size() == kQualityFactors.size());
static_assert(choices::lfoShape.size() == static_cast<std::size_t>(hba::dsp::LaneWaveform::drift) + 1);

inline float clampValue(const ParamSpec& s, float v) noexcept HBA_NONBLOCKING {
    return hba::core::clampParam(v, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}

inline float toNormalised(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}
inline float fromNormalised(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

// How a parameter's value reads as text (hba/core/value_text.h): a bipolar range carries a sign, Tune shows
// its note.
constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    return {s.unit, s.min < 0.0f, s.id == ParamId::tuneHz};
}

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
    void set(ParamId id, float v) noexcept HBA_NONBLOCKING {
        values[static_cast<std::size_t>(id)] = clampValue(spec(id), v);
    }
    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(real(id) + 0.5f), static_cast<int>(s.min), static_cast<int>(s.max));
    }
    bool flag(ParamId id) const noexcept HBA_NONBLOCKING { return real(id) >= 0.5f; }
};

std::optional<ParamId> findParam(std::string_view key);

// "52.0 Hz G#1", "62%", "145 ms", "-0.3 dB", "90°", "2.35×", a choice's name, "On".
std::string formatValue(const ParamSpec& s, float real);
// A typed value, read the way formatValue writes it (and the shared forms: "2.4k", "0.5 s", "-3 dB",
// "x2.5", a note name for Tune, a choice's name, "on"/"off"). Clamped to the range; nothing if unreadable.
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);
std::string noteNameForHz(float hz);

} // namespace dt
