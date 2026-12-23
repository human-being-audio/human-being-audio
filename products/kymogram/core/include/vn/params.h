// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kymogram's parameters: one table the engine, the editor, the host and the presets all read.
#pragma once

#include <hba/core/automation.h>

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/sample_engine_params.h>
#include <hba/core/value_text.h>
#include <hba/dsp/control.h>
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

namespace vn {

inline constexpr int kMacroCount = 8;
// Four LFOs (lanes 0..3, global) and two function generators (lanes 4 and 5, run per voice).
inline constexpr int kModCount = 6;
inline constexpr int kLfoCount = 4;
inline constexpr int kFuncCount = 2;
inline constexpr int kMaxVoices = 12;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t {
    macro,
    source,
    time,
    dac,
    filter,
    envelopes,
    space,
    voicing,
    motion,
    setup,
    engine
};

enum class ParamId : std::uint8_t {
    // Bank 0 (0..7): macros
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 1 (8..15): source and loop window
    source,
    playMode,
    start,
    loopLength,
    loopXfade,
    direction,
    freeze,
    tune,

    // Bank 2 (16..23): the converter
    dacClock,
    interp,
    bits,
    muLaw,
    recon,
    preamp,
    fine,
    subLevel,

    // Bank 3 (24..31): the z-plane filter
    zModel,
    zMorph,
    zFreq,
    zTransform,
    zDrive,
    zKeytrack,
    zPoles,
    zEnvAmt,

    // Bank 4 (32..39): amp and filter envelopes
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    fltAttack,
    fltDecay,
    fltSustain,
    fltRelease,

    // Bank 5 (40..47): bus drive, ensemble and dub delay
    busDrive,
    chorusMix,
    chorusDepth,
    chorusRate,
    delayMix,
    delayDiv,
    delayFeedback,
    delayTone,

    // Bank 6 (48..55): shimmer room, voice spread and output
    roomMix,
    roomSize,
    roomShimmer,
    roomDamp,
    spread,
    drift,
    velToAmp,
    outputGain,

    // Bank 7 (56..63): time and motion
    timeMode,
    timeSpeed,
    timeGrain,
    timeSmooth,
    motion,
    mod1Speed,
    mod2Speed,
    startRnd,

    // The studio voicing section (hba::kit::Voicing)
    voiceMode,
    glideMode,
    glideMs,
    bendRange,
    octave,
    quality,

    // Setup
    subOctave,
    zeroLock,
    scanMode,
    delayPingPong,
    limit,
    ceiling,
    touchPlay,
    mod3Speed,
    mod4Speed,
    mod5Speed,
    mod6Speed,
    velToFilt,
    velToStart,
    timeFit,
    sliceTrigger,
    sliceChoke,
    endFade,

    // Six modulators, 13 fields each (their speeds live above)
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

    mod5On,
    mod5Rate,
    mod5Phase,
    mod5Depth,
    mod5Shape,
    mod5Follow,
    mod5Ratio,
    mod5Mode,
    mod5Hz,
    mod5Sustain,
    mod5Loop,
    mod5Feel,
    mod5Swing,

    mod6On,
    mod6Rate,
    mod6Phase,
    mod6Depth,
    mod6Shape,
    mod6Follow,
    mod6Ratio,
    mod6Mode,
    mod6Hz,
    mod6Sustain,
    mod6Loop,
    mod6Feel,
    mod6Swing,

    // session concert pitch reference (A4 = 415..466 Hz, default 440 Hz)
    refPitch,
    engine,
    sampleFirst,
    count = sampleFirst + hba::core::kSampleFieldCount
};

enum class SampleEngine : std::uint8_t { classic, granular, additive, spectral };

constexpr ParamId sampleParam(hba::core::SampleField field) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::sampleFirst) + static_cast<int>(field));
}

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);
inline constexpr int kFeaturedCount = 64;
static_assert(kFeaturedCount % 8 == 0, "keep whole banks of eight for Push");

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
inline constexpr int kModParamStride = 13;

constexpr ParamId modParam(int mod, ModField field) noexcept {
    const int m = std::clamp(mod, 0, kModCount - 1);
    if (field == ModField::speed) {
        constexpr std::array<ParamId, kModCount> kSpeeds{ParamId::mod1Speed, ParamId::mod2Speed, ParamId::mod3Speed,
                                                         ParamId::mod4Speed, ParamId::mod5Speed, ParamId::mod6Speed};
        return kSpeeds[static_cast<std::size_t>(m)];
    }
    const int f = static_cast<int>(field);
    const int index = f < static_cast<int>(ModField::speed) ? f : f - 1;
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + m * kModParamStride + index);
}

constexpr ParamId macroParam(int macro) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}

constexpr bool isFuncLane(int mod) noexcept { return mod >= kLfoCount && mod < kModCount; }

// How a voice reads its source.
enum class PlayMode : std::uint8_t {
    chromatic = 0, // from Start, looping the window, pitched from the source's root
    wavescan = 1,  // a scan table read one frame at a time, Start choosing the frame
    slice = 2,     // each key from C4 (MIDI 60) up plays the next slice once
    loopSynth = 3, // the window repeats at the note's frequency: the window is the waveform
    count = 4
};

enum class Direction : std::uint8_t { forward = 0, reverse = 1, pingPong = 2, step = 3, oneShot = 4, count = 5 };

// How the converter reads between the source's samples.
enum class Interp : std::uint8_t { hold = 0, linear = 1, cubic = 2, sinc = 3, count = 4 };

// The converter's output filter.
enum class Recon : std::uint8_t { butterworth = 0, warm = 1, raw = 2, count = 3 };

enum class VoiceMode : std::uint8_t { poly = 0, mono = 1, legato = 2 };

// How a voice moves through time. Varispeed reads the source like tape, so Speed moves its pitch too; Stretch and
// Beats read it in grains at the key's pitch while a time head moves through it at Speed.
enum class TimeMode : std::uint8_t { varispeed = 0, stretch = 1, beats = 2, count = 3 };

// Slice mode: Gate plays a slice while its key is held; One Shot plays the whole slice once, whatever the key does.
enum class SliceTrigger : std::uint8_t { gate = 0, oneShot = 1, count = 2 };
enum class GlideMode : std::uint8_t { always = 0, legato = 1 };

inline constexpr int kScanTableCount = 12;
inline constexpr int kVaultSampleCount = 12;
inline constexpr int kVaultCount = kScanTableCount + kVaultSampleCount;
// The last source: the player's own sample.
inline constexpr int kUserSource = kVaultCount;
inline constexpr int kSourceCount = kVaultCount + 1;
inline constexpr int kZModelCount = 16;
// Slice mode: C4 (MIDI 60) plays the first slice.
inline constexpr int kSliceBaseNote = 60;
inline constexpr int kMaxSlices = 16;

struct ParamSpec {
    ParamId id{};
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
    ModTiming timing = ModTiming::block;
    float mutate = 0.0f;
    Section section = Section::source;
    bool whole = false;
    bool steppedDestination = false;
    bool automatable = true;
};

namespace choices {
inline constexpr std::array<std::string_view, 4> engine{"Classic", "Granular", "Additive", "Spectral"};
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, kSourceCount> source{
    "Formant Choir",   "Spectral Metal", "Brass Sweep", "Bell Glass",  "Hollow Reed",  "Dark Reese",   "Acid Harmonic",
    "Digital Organ",   "Bowed Formant",  "Crystal Pad", "Sub Fold",    "Synth String", "Minor 9 Stab", "Tine Dub Chord",
    "Jungle Break",    "Dusty Pad",      "Reese Sub",   "Vocal Chop",  "FM Metal Hit", "Rave Whirl",   "Garage Organ",
    "Industrial Loop", "Glass Bells",    "Tape Choir",  "User Sample",
};
inline constexpr std::array<std::string_view, 4> playMode{"Chromatic", "Wavescan", "Slice", "Loop Synth"};
inline constexpr std::array<std::string_view, 5> direction{"Forward", "Reverse", "Ping-Pong", "Step", "One Shot"};
inline constexpr std::array<std::string_view, 4> interp{"Hold", "Linear", "Cubic", "Sinc"};
inline constexpr std::array<std::string_view, 3> recon{"Butterworth", "Warm 12 dB", "Raw"};
inline constexpr std::array<std::string_view, kZModelCount> zModel{
    "Peak Morph", "Vocal Ah-Ee",    "Phase Shift",  "Wing Phaser",  "Swept Formant", "Acid 24-Notch",
    "Sub Scoop",  "Dual Resonator", "Flange Comb",  "Liquid LP-HP", "Metal Cavity",  "Hollow Tube",
    "Talkbox",    "Neuro Snarl",    "Warm Tape LP", "Allpass Warp",
};
inline constexpr std::array<std::string_view, 2> zPoles{"6-Pole", "12-Pole"};
inline constexpr std::array<std::string_view, 9> delayDiv{
    "1/16", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2", "1/1",
};
inline constexpr std::array<std::string_view, 2> subOctave{"0 oct", "-1 oct"};
inline constexpr std::array<std::string_view, 2> scanMode{"Smooth", "Stepped"};
inline constexpr std::array<std::string_view, 3> voiceMode{"Poly", "Mono", "Legato"};
inline constexpr std::array<std::string_view, 2> glideMode{"Always", "Legato"};
inline constexpr std::array<std::string_view, 5> bendRange{
    "\xc2\xb1"
    "2 st",
    "\xc2\xb1"
    "7 st",
    "\xc2\xb1"
    "12 st",
    "\xc2\xb1"
    "24 st",
    "\xc2\xb1"
    "48 st",
};
inline constexpr std::array<std::string_view, 3> quality{"1\xc3\x97", "2\xc3\x97", "4\xc3\x97"};
inline constexpr std::array<std::string_view, 3> timeMode{"Varispeed", "Stretch", "Beats"};
inline constexpr std::array<std::string_view, 8> timeFit{"Off",    "1 beat", "2 beats", "1 bar",
                                                         "2 bars", "4 bars", "8 bars",  "16 bars"};
inline constexpr std::array<std::string_view, 2> sliceTrigger{"Gate", "One Shot"};

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own",   "LFO 1",  "LFO 2", "LFO 3",
                                                                       "LFO 4", "Func 1", "Func 2"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<int, 3> kQualityFactors{1, 2, 4};
inline constexpr std::array<float, 5> kBendSemitones{2.0f, 7.0f, 12.0f, 24.0f, 48.0f};
// Fit: how many beats the whole source lasts at the host's tempo (0 = Off).
inline constexpr std::array<double, 8> kTimeFitBeats{0.0, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0};
inline constexpr std::array<double, 9> kDelayDivQuarters{0.25, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0};
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

// The loop window's shortest length, in source samples, whatever Loop Length says.
inline constexpr int kMinLoopSamples = 16;
inline constexpr float kMinLoopFraction = 0.0002f;

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

namespace detail {

constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}

constexpr ParamSpec macro(ParamId id, std::string_view key, std::string_view name) {
    return {.id = id,
            .key = key,
            .name = name,
            .unit = Unit::percent,
            .featured = true,
            .mod = ModScale::none,
            .section = Section::macro};
}

constexpr ParamSpec pct(ParamId id, std::string_view key, std::string_view name, float def, Section sec,
                        float mut = 0.0f, float reach = 0.0f, bool featured = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .def = def,
            .unit = Unit::percent,
            .featured = featured,
            .modReach = reach,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec bip(ParamId id, std::string_view key, std::string_view name, float def, Section sec,
                        float mut = 0.0f, float reach = 0.0f, bool featured = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = -1.0f,
            .max = 1.0f,
            .def = def,
            .unit = Unit::percent,
            .featured = featured,
            .modReach = reach,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec rng(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                        Unit unit, float skew, Section sec, float mut = 0.0f, float reach = 0.0f, bool featured = true,
                        ModScale mod = ModScale::automatic) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = min,
            .max = max,
            .def = def,
            .unit = unit,
            .skew = skew,
            .featured = featured,
            .mod = mod,
            .modReach = reach,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec ch(ParamId id, std::string_view key, std::string_view name, std::span<const std::string_view> list,
                       int defIdx, Section sec, float mut = 0.0f, bool featured = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::choice,
            .min = 0.0f,
            .max = static_cast<float>(list.size() - 1u),
            .def = static_cast<float>(defIdx),
            .choices = list,
            .featured = featured,
            .mod = ModScale::none,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec tog(ParamId id, std::string_view key, std::string_view name, bool defOn, Section sec,
                        bool featured = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .min = 0.0f,
            .max = 1.0f,
            .def = defOn ? 1.0f : 0.0f,
            .choices = choices::offOn,
            .featured = featured,
            .mod = ModScale::none,
            .section = sec};
}

constexpr ParamSpec speed(ParamId id, std::string_view key, std::string_view name, bool featured) {
    return rng(id, key, name, 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion, 0.0f, 2.0f, featured);
}

} // namespace detail

namespace detail {
// LFO 1-4 and Func 1-2: keyed mod1..mod6, named by what each lane is.
inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>();
inline constexpr auto kLfoText = hba::core::laneTexts<kLfoCount>({.nameStem = "LFO"});
inline constexpr auto kFuncText = hba::core::laneTexts<kModCount - kLfoCount>({.nameStem = "Func"});

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    const auto& names = isFuncLane(row.lane) ? kFuncText[static_cast<std::size_t>(row.lane - kLfoCount)]
                                             : kLfoText[static_cast<std::size_t>(row.lane)];
    ParamSpec s{.id = modParam(row.lane, hba::core::laneField<ModField>(row.field)),
                .key = row.key,
                .name = names.name(row.field),
                .min = row.min,
                .max = row.max,
                .def = row.def,
                .featured = false,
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

inline constexpr auto kSampleText = hba::core::sampleText(-1, {.keyStem = "engine", .nameStem = "Engine"});
constexpr ParamSpec sampleSpec(const hba::core::SampleRow& row) {
    auto s = rng(sampleParam(row.field), row.key, row.name, row.min, row.max, row.def, row.unit, row.skew,
                 Section::engine, 0.0f, row.skew == 0.0f ? 0.0f : row.max - row.min, false);
    s.whole = row.whole;
    if (!row.choices.empty()) {
        s.kind = ParamKind::choice;
        s.choices = row.choices;
        s.steppedDestination = true;
    }
    return s;
}

inline constexpr ParamSpec kFixedRows[]{
    detail::macro(ParamId::macro1, "macro1", "Macro 1"),
    detail::macro(ParamId::macro2, "macro2", "Macro 2"),
    detail::macro(ParamId::macro3, "macro3", "Macro 3"),
    detail::macro(ParamId::macro4, "macro4", "Macro 4"),
    detail::macro(ParamId::macro5, "macro5", "Macro 5"),
    detail::macro(ParamId::macro6, "macro6", "Macro 6"),
    detail::macro(ParamId::macro7, "macro7", "Macro 7"),
    detail::macro(ParamId::macro8, "macro8", "Macro 8"),

    detail::ch(ParamId::source, "source", "Source", choices::source, 12, Section::source),
    detail::ch(ParamId::playMode, "playMode", "Play Mode", choices::playMode, 0, Section::source),
    detail::mutates(0.30f, detail::pct(ParamId::start, "start", "Start", 0.0f, Section::source, 0.0f, 1.0f)),
    detail::mutates(0.25f, detail::rng(ParamId::loopLength, "loopLength", "Loop Length", kMinLoopFraction, 1.0f, 1.0f,
                                       Unit::percent, 0.0f, Section::source, 0.0f, 6.0f)),
    detail::mutates(0.20f,
                    detail::pct(ParamId::loopXfade, "loopXfade", "Crossfade", 0.10f, Section::source, 0.0f, 1.0f)),
    detail::ch(ParamId::direction, "direction", "Direction", choices::direction, 0, Section::source),
    detail::tog(ParamId::freeze, "freeze", "Freeze", false, Section::source),
    detail::rng(ParamId::tune, "tune", "Tune", -24.0f, 24.0f, 0.0f, Unit::semitones, 1.0f, Section::source, 0.0f,
                24.0f),

    detail::mutates(0.30f, detail::rng(ParamId::dacClock, "dacClock", "Clock", 4000.0f, 48000.0f, 32000.0f, Unit::hz,
                                       0.0f, Section::dac, 0.0f, 3.5f)),
    detail::ch(ParamId::interp, "interp", "Interpolation", choices::interp, 2, Section::dac),
    detail::mutates(0.30f, detail::rng(ParamId::bits, "bits", "Bits", 6.0f, 24.0f, 16.0f, Unit::none, 1.0f,
                                       Section::dac, 0.0f, 18.0f)),
    detail::tog(ParamId::muLaw, "muLaw", "\xc2\xb5-Law", false, Section::dac),
    detail::ch(ParamId::recon, "recon", "Output Filter", choices::recon, 0, Section::dac),
    detail::mutates(0.25f, detail::pct(ParamId::preamp, "preamp", "Preamp", 0.12f, Section::dac, 0.0f, 1.0f)),
    detail::rng(ParamId::fine, "fine", "Fine", -100.0f, 100.0f, 0.0f, Unit::cents, 1.0f, Section::dac, 0.0f, 100.0f),
    detail::pct(ParamId::subLevel, "subLevel", "Sub", 0.0f, Section::dac, 0.0f, 1.0f),

    detail::ch(ParamId::zModel, "zModel", "Filter Model", choices::zModel, 14, Section::filter),
    detail::mutates(0.40f, detail::pct(ParamId::zMorph, "zMorph", "Morph", 0.0f, Section::filter, 0.0f, 1.0f)),
    detail::mutates(0.35f, detail::pct(ParamId::zFreq, "zFreq", "Frequency", 0.75f, Section::filter, 0.0f, 1.0f)),
    detail::mutates(0.30f,
                    detail::pct(ParamId::zTransform, "zTransform", "Transform", 0.5f, Section::filter, 0.0f, 1.0f)),
    detail::mutates(0.20f, detail::pct(ParamId::zDrive, "zDrive", "Filter Drive", 0.0f, Section::filter, 0.0f, 1.0f)),
    detail::pct(ParamId::zKeytrack, "zKeytrack", "Keytrack", 0.5f, Section::filter, 0.0f, 1.0f),
    detail::ch(ParamId::zPoles, "zPoles", "Poles", choices::zPoles, 0, Section::filter),
    detail::mutates(0.25f, detail::bip(ParamId::zEnvAmt, "zEnvAmt", "Filter Env", 0.0f, Section::filter, 0.0f, 1.0f)),

    detail::rng(ParamId::ampAttack, "ampAttack", "Amp Attack", 0.5f, 6000.0f, 1.5f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 3.0f),
    detail::rng(ParamId::ampDecay, "ampDecay", "Amp Decay", 10.0f, 8000.0f, 600.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 2.5f),
    detail::pct(ParamId::ampSustain, "ampSustain", "Amp Sustain", 1.0f, Section::envelopes, 0.0f, 1.0f),
    detail::rng(ParamId::ampRelease, "ampRelease", "Amp Release", 10.0f, 10000.0f, 220.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::rng(ParamId::fltAttack, "fltAttack", "Filter Attack", 0.5f, 6000.0f, 1.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::rng(ParamId::fltDecay, "fltDecay", "Filter Decay", 10.0f, 8000.0f, 480.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 2.5f),
    detail::pct(ParamId::fltSustain, "fltSustain", "Filter Sustain", 0.0f, Section::envelopes, 0.0f, 1.0f),
    detail::rng(ParamId::fltRelease, "fltRelease", "Filter Release", 10.0f, 10000.0f, 300.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),

    detail::pct(ParamId::busDrive, "busDrive", "Bus Drive", 0.10f, Section::space, 0.0f, 1.0f),
    detail::pct(ParamId::chorusMix, "chorusMix", "Ensemble", 0.0f, Section::space, 0.0f, 1.0f),
    detail::mutates(
        0.20f, detail::pct(ParamId::chorusDepth, "chorusDepth", "Ensemble Depth", 0.4f, Section::space, 0.0f, 1.0f)),
    detail::rng(ParamId::chorusRate, "chorusRate", "Ensemble Rate", 0.08f, 3.5f, 0.5f, Unit::hz, 0.0f, Section::space,
                0.0f, 2.0f),
    detail::pct(ParamId::delayMix, "delayMix", "Dub Delay", 0.0f, Section::space, 0.0f, 1.0f),
    detail::ch(ParamId::delayDiv, "delayDiv", "Delay Time", choices::delayDiv, 3, Section::space),
    detail::rng(ParamId::delayFeedback, "delayFeedback", "Delay Feedback", 0.0f, 0.95f, 0.40f, Unit::percent, 1.0f,
                Section::space, 0.0f, 0.8f),
    detail::mutates(0.20f,
                    detail::pct(ParamId::delayTone, "delayTone", "Delay Tone", 0.45f, Section::space, 0.0f, 1.0f)),

    detail::pct(ParamId::roomMix, "roomMix", "Room", 0.0f, Section::space, 0.0f, 1.0f),
    detail::mutates(0.20f, detail::pct(ParamId::roomSize, "roomSize", "Room Size", 0.55f, Section::space, 0.0f, 1.0f)),
    detail::pct(ParamId::roomShimmer, "roomShimmer", "Shimmer", 0.0f, Section::space, 0.0f, 1.0f),
    detail::mutates(0.20f, detail::pct(ParamId::roomDamp, "roomDamp", "Room Damp", 0.40f, Section::space, 0.0f, 1.0f)),
    detail::pct(ParamId::spread, "spread", "Spread", 0.30f, Section::space, 0.0f, 1.0f),
    detail::mutates(0.20f, detail::pct(ParamId::drift, "drift", "Drift", 0.10f, Section::source, 0.0f, 1.0f)),
    detail::pct(ParamId::velToAmp, "velToAmp", "Velocity", 0.60f, Section::envelopes, 0.0f, 1.0f),
    detail::rng(ParamId::outputGain, "outputGain", "Output", -24.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::space, 0.0f,
                18.0f),

    detail::ch(ParamId::timeMode, "timeMode", "Time", choices::timeMode, 0, Section::time),
    // Skew 2 puts 100% at the middle of the travel: a quarter speed at a quarter, four times at the top.
    detail::rng(ParamId::timeSpeed, "timeSpeed", "Speed", 0.0f, 4.0f, 1.0f, Unit::percent, 2.0f, Section::time, 0.0f,
                1.0f),
    detail::mutates(0.20f, detail::rng(ParamId::timeGrain, "timeGrain", "Grain", 8.0f, 250.0f, 60.0f, Unit::ms, 0.0f,
                                       Section::time, 0.0f, 2.0f)),
    detail::mutates(0.20f, detail::pct(ParamId::timeSmooth, "timeSmooth", "Smooth", 0.70f, Section::time, 0.0f, 1.0f)),
    detail::pct(ParamId::motion, "motion", "Motion", 1.0f, Section::motion, 0.0f, 1.0f),
    detail::speed(ParamId::mod1Speed, "mod1Speed", "LFO 1 Speed", true),
    detail::speed(ParamId::mod2Speed, "mod2Speed", "LFO 2 Speed", true),
    detail::pct(ParamId::startRnd, "startRnd", "Start Random", 0.0f, Section::source, 0.0f, 1.0f),

    detail::ch(ParamId::voiceMode, "voiceMode", "Voice", choices::voiceMode, 0, Section::voicing, 0.0f, false),
    detail::ch(ParamId::glideMode, "glideMode", "Portamento", choices::glideMode, 1, Section::voicing, 0.0f, false),
    detail::rng(ParamId::glideMs, "glideMs", "Glide", 0.0f, 500.0f, 15.0f, Unit::ms, 2.5f, Section::voicing, 0.0f,
                250.0f, false),
    detail::ch(ParamId::bendRange, "bendRange", "Bend", choices::bendRange, 0, Section::voicing, 0.0f, false),
    detail::rng(ParamId::octave, "octave", "Octave", -2.0f, 2.0f, 0.0f, Unit::none, 1.0f, Section::voicing, 0.0f, 0.0f,
                false, ModScale::none),
    detail::ch(ParamId::quality, "quality", "Quality", choices::quality, 1, Section::voicing, 0.0f, false),

    detail::ch(ParamId::subOctave, "subOctave", "Sub Octave", choices::subOctave, 1, Section::dac, 0.0f, false),
    detail::tog(ParamId::zeroLock, "zeroLock", "Zero Lock", true, Section::source, false),
    detail::ch(ParamId::scanMode, "scanMode", "Scan", choices::scanMode, 0, Section::source, 0.0f, false),
    detail::tog(ParamId::delayPingPong, "delayPingPong", "Ping-Pong", true, Section::space, false),
    detail::tog(ParamId::limit, "limit", "Limiter", true, Section::space, false),
    detail::rng(ParamId::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.5f, Unit::dB, 1.0f, Section::space, 0.0f, 0.0f,
                false, ModScale::none),
    detail::tog(ParamId::touchPlay, "touchPlay", "Touch Play", true, Section::setup, false),
    detail::speed(ParamId::mod3Speed, "mod3Speed", "LFO 3 Speed", false),
    detail::speed(ParamId::mod4Speed, "mod4Speed", "LFO 4 Speed", false),
    detail::speed(ParamId::mod5Speed, "mod5Speed", "Func 1 Speed", false),
    detail::speed(ParamId::mod6Speed, "mod6Speed", "Func 2 Speed", false),
    detail::pct(ParamId::velToFilt, "velToFilt", "Vel to Filter", 0.25f, Section::envelopes, 0.0f, 1.0f, false),
    detail::pct(ParamId::velToStart, "velToStart", "Vel to Start", 0.0f, Section::source, 0.0f, 1.0f, false),
    detail::ch(ParamId::timeFit, "timeFit", "Fit", choices::timeFit, 0, Section::time, 0.0f, false),
    detail::ch(ParamId::sliceTrigger, "sliceTrigger", "Slice Keys", choices::sliceTrigger, 0, Section::time, 0.0f,
               false),
    detail::tog(ParamId::sliceChoke, "sliceChoke", "Choke", false, Section::time, false),
    detail::rng(ParamId::endFade, "endFade", "End Fade", 0.0f, 250.0f, 4.0f, Unit::ms, 1.6f, Section::time, 0.0f, 0.0f,
                false),
};
} // namespace detail

inline constexpr auto kParams = hba::core::hostTable(
    hba::core::joinRows(
        std::to_array(detail::kFixedRows), detail::lane(0, {.on = 1.0f, .rate = 5}),
        detail::lane(1, {.rate = 7, .shape = 1}), detail::lane(2, {.rate = 6, .shape = 7, .mode = 3}),
        detail::lane(3, {.rate = 8, .shape = 5}),
        detail::lane(4, {.on = 1.0f, .rate = 6, .shape = 6, .mode = 2, .sustain = 0.55f, .loop = 1.0f}),
        detail::lane(5, {.rate = 7, .shape = 6, .mode = 2}),
        std::array<ParamSpec, 1>{detail::rng(ParamId::refPitch, "refPitch", "A4 Pitch", 415.0f, 466.0f, 440.0f,
                                             Unit::hz, 1.0f, Section::voicing, 0.0f, 0.0f, false, ModScale::none)},
        std::array{detail::ch(ParamId::engine, "engine", "Engine", choices::engine, 0, Section::engine, 0.0f, false)},
        hba::core::writeSampleRows<ParamSpec>(hba::core::sampleRows(detail::kSampleText, -1), detail::sampleSpec)),
    {"quality", "touchPlay", "refPitch"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);

static_assert(
    [] {
        int n = 0;
        for (std::size_t i = 0; i < kParamCount; ++i) {
            if (static_cast<std::size_t>(kParams[i].id) != i)
                return false;
            if (kParams[i].featured)
                ++n;
        }
        return n == kFeaturedCount;
    }(),
    "kParams order and kFeaturedCount must match");

constexpr const ParamSpec& spec(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }

inline bool isIntegerParam(const ParamSpec& spec) noexcept HBA_NONBLOCKING {
    return spec.kind != ParamKind::continuous || spec.id == ParamId::octave;
}

inline float toNormalized(const ParamSpec& spec, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(spec.whole ? std::round(real) : real, spec.min, spec.max, spec.def, spec.skew,
                                          !isIntegerParam(spec));
}
inline float fromNormalized(const ParamSpec& spec, float norm) noexcept HBA_NONBLOCKING {
    const auto value =
        hba::core::fromNormalisedLogSkew(norm, spec.min, spec.max, spec.def, spec.skew, !isIntegerParam(spec));
    return spec.whole ? std::round(value) : value;
}
inline float clampValue(const ParamSpec& spec, float real) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(real))
        return spec.def;
    const float clamped = std::clamp(real, spec.min, spec.max);
    if (spec.whole || isIntegerParam(spec))
        return std::round(clamped);
    return clamped;
}

struct Params {
    std::array<float, kParamCount> values{};

    Params() noexcept {
        for (std::size_t i = 0; i < kParamCount; ++i)
            values[i] = kParams[i].def;
    }

    float& operator[](ParamId id) noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    float operator[](ParamId id) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    bool on(ParamId id) const noexcept HBA_NONBLOCKING { return (*this)[id] >= 0.5f; }
    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), 0,
                          std::max(0, static_cast<int>(s.choices.size()) - 1));
    }
    bool operator==(const Params&) const = default;
};

std::string formatValue(const ParamSpec& spec, float real);
std::optional<float> parseValue(const ParamSpec& spec, std::string_view text);
std::optional<ParamId> findParam(std::string_view key);

} // namespace vn
