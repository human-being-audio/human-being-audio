// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Nitride canonical parameter catalog, enums, scaling, and formatting shared by Engine and UI.
#pragma once

#include <hba/core/automation.h>

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/control.h>
#include <hba/dsp/dual_response.h>
#include <hba/dsp/dual_shaper.h>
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

namespace hl {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kMaxVoices = 12;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t { macro, osc, filter, envelopes, space, voicing, motion, setup };

enum class ParamId : std::uint8_t {
    // Bank 0 (0..7): Performance Macros
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 1 (8..15): Oscillator A — Band-Limited Wavetable & Modifier
    oscATable,
    oscAPos,
    oscAModMode,
    oscAWarp,
    oscALevel,
    oscAPan,
    unisonVoices,
    unisonDetune,

    // Bank 2 (16..23): Oscillator B (Thru-Zero FM) & Strike Exciter
    oscBShape,
    oscBPitch,
    oscBFine,
    oscBFmAmt,
    oscBRingAmt,
    oscBLevel,
    strikeMode,
    strikeLevel,

    // Bank 3 (24..31): Filter 1 & Inter-Stage Nonlinear Shaper
    filt1Model,
    filt1Cutoff,
    filt1Res,
    filt1Shape,
    filt1EnvAmt,
    filt1FmAmt,
    driveMode,
    driveAmt,

    // Bank 4 (32..39): Filter 2, Dual Routing & Clean Sub Anchor
    filt2Model,
    filt2Cutoff,
    filt2Res,
    filt2Shape,
    filt2EnvAmt,
    filtRouting,
    filtBalance,
    subLevel,

    // Bank 5 (40..47): Amp & Filter Envelopes
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    fltAttack,
    fltDecay,
    fltSustain,
    fltRelease,

    // Bank 6 (48..55): Mod Envelope & Output Space Mix
    modAttack,
    modDecay,
    modSustain,
    modRelease,
    chorusMix,
    phaserMix,
    echoMix,
    outputGain,

    // Bank 7 (56..63): Deep Space Shaping & Motion Global
    chorusDepth,
    phaserRate,
    echoTime,
    echoFeedback,
    echoDiffusion,
    motion,
    mod1Speed,
    mod2Speed,

    // Standard Studio Voicing (hba::kit::Voicing)
    voiceMode,
    glideMode,
    glideMs,
    bendRange,
    octave,
    quality,

    // Setup & Calibration
    oscAOctave,
    oscBRatioMode,
    oscBFeedback,
    strikeTone,
    strikeDecay,
    filt1KeyTrack,
    filt2KeyTrack,
    filtGainComp,
    velToAmp,
    velToFilt,
    chorusRate,
    phaserFeedback,
    echoSync,
    echoDiv,
    echoDamp,
    limit,
    ceiling,
    touchPlay,
    mod3Speed,
    mod4Speed,

    // 4 Motion Modulators (13 fields each; Speeds live above)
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
    oscABank,
    refPitch,

    count
};

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);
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
    swing
};
inline constexpr int kModParamStride = 13;

constexpr ParamId modParam(int mod, ModField field) noexcept {
    const int m = std::clamp(mod, 0, kModCount - 1);
    if (field == ModField::speed) {
        if (m == 0)
            return ParamId::mod1Speed;
        if (m == 1)
            return ParamId::mod2Speed;
        return static_cast<ParamId>(static_cast<int>(ParamId::mod3Speed) + (m - 2));
    }
    const int f = static_cast<int>(field);
    const int index = f < static_cast<int>(ModField::speed) ? f : f - 1;
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + m * kModParamStride + index);
}

constexpr ParamId macroParam(int macro) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}

enum class OscModMode : std::uint8_t {
    clean = 0,
    waveWrap = 1,
    phaseBend = 2,
    spectralTilt = 3,
    edgeXor = 4,
    hardSync = 5,
    count = 6
};

enum class OscBShape : std::uint8_t {
    sine = 0,
    tri = 1,
    saw = 2,
    pulse = 3,
    softBell = 4,
    formant = 5,
    super3 = 6,
    feedback = 7,
    count = 8
};

enum class StrikeMode : std::uint8_t { mallet = 0, tine = 1, pluck = 2, breath = 3, bow = 4, lfsrAir = 5, count = 6 };

using hba::dsp::dual::FilterModel;
inline constexpr int kFilt1ModelCount = 10;
inline constexpr int kFilt2ModelCount = 11;

using hba::dsp::dual::FilterRouting;

using hba::dsp::dual::DriveMode;

enum class VoiceMode : std::uint8_t { poly = 0, mono = 1, legato = 2 };
enum class GlideMode : std::uint8_t { always = 0, legato = 1 };

inline constexpr int kTablesPerBank = 16;
inline constexpr int kWavetableCount = 2 * kTablesPerBank;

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
    Section section = Section::osc;
    bool automatable = true;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 2> wavetableBank{"Original", "Contrast"};
inline constexpr std::array<std::string_view, kTablesPerBank> wavetable{
    "Analog Pure",    "Crystal Glass", "Tine Electric", "Hollow Organ",  "Formant Choir", "Brass Horn",
    "Resonant Sweep", "Digital Glaze", "Pluck String",  "Metallic Bell", "Sync Edge",     "Woody Reed",
    "Sub Fold",       "Pulse Lush",    "Transwave Air", "Liquid Metal",
};
inline constexpr std::array<std::string_view, 6> oscModMode{
    "Clean", "WaveWrap", "PhaseBend", "Tilt", "EdgeXOR", "HardSync",
};
inline constexpr std::array<std::string_view, 4> unisonVoices{"1", "2", "3", "5"};
inline constexpr std::array<std::string_view, 8> oscBShape{
    "Sine", "Triangle", "Saw", "Pulse", "Soft Bell", "Formant", "Super 3", "Feedback",
};
inline constexpr std::array<std::string_view, 6> strikeMode{
    "Mallet", "Tine", "Pluck", "Breath", "Bow", "LFSR Air",
};
inline constexpr std::array<std::string_view, kFilt1ModelCount> filt1Model{
    "Sine LP 24", "Comp LP 24", "Edge LP 24", "Morph 12", "Diode 18", "Phase Warp", "Comb+", "Comb-", "BP 24", "HP 24",
};
inline constexpr std::array<std::string_view, kFilt2ModelCount> filt2Model{
    "Bypass",     "Sine LP 24", "Comp LP 24", "Edge LP 24", "Morph 12", "Diode 18",
    "Phase Warp", "Comb+",      "Comb-",      "BP 24",      "HP 24",
};
inline constexpr std::array<std::string_view, 4> filtRouting{"Series", "Parallel", "Split", "Cross-FB"};
inline constexpr std::array<std::string_view, 5> driveMode{"Clean", "Quartic", "Cubic", "WaveWrap", "SineClip"};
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
inline constexpr std::array<std::string_view, 9> echoDiv{
    "1/16", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2", "1/1",
};

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<int, 4> kUnisonCounts{1, 2, 3, 5};
inline constexpr std::array<int, 3> kQualityFactors{1, 2, 4};
inline constexpr std::array<float, 5> kBendSemitones{2.0f, 7.0f, 12.0f, 24.0f, 48.0f};
inline constexpr std::array<double, 9> kEchoDivQuarters{0.25, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0};
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

// Harmonic FM ratios indexed when oscBRatioMode is enabled (mapped linearly from -24..+24 st).
inline constexpr std::array<double, 13> kFmRatios{
    0.5, 0.75, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 5.0, 6.0, 7.0, 8.0,
};

// Osc A's octave switch as a multiple of the note's pitch.
inline double oscAOctaveMultiplier(double octave) noexcept HBA_NONBLOCKING { return std::exp2(std::round(octave)); }

inline double oscBFreqMultiplier(double pitchSt, double fineCents, bool ratioMode) noexcept HBA_NONBLOCKING {
    if (!ratioMode)
        return std::exp2((pitchSt + fineCents * 0.01) / 12.0);
    const double t = std::clamp((pitchSt + 24.0) / 48.0, 0.0, 1.0);
    const auto idx = static_cast<std::size_t>(std::lround(t * static_cast<double>(kFmRatios.size() - 1u)));
    return kFmRatios[idx] * std::exp2(fineCents / 1200.0);
}

constexpr FilterModel filt1ModelAt(int choice) noexcept {
    return static_cast<FilterModel>(std::clamp(choice, 0, kFilt1ModelCount - 1));
}

constexpr FilterModel filt2ModelAt(int choice) noexcept {
    const int c = std::clamp(choice, 0, kFilt2ModelCount - 1);
    return c == 0 ? FilterModel::bypass : static_cast<FilterModel>(c - 1);
}

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

namespace detail {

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
} // namespace detail

namespace detail {
inline constexpr ParamSpec kFixedRows[]{
    // Bank 0 (0..7): Performance Macros
    detail::macro(ParamId::macro1, "macro1", "Macro 1"),
    detail::macro(ParamId::macro2, "macro2", "Macro 2"),
    detail::macro(ParamId::macro3, "macro3", "Macro 3"),
    detail::macro(ParamId::macro4, "macro4", "Macro 4"),
    detail::macro(ParamId::macro5, "macro5", "Macro 5"),
    detail::macro(ParamId::macro6, "macro6", "Macro 6"),
    detail::macro(ParamId::macro7, "macro7", "Macro 7"),
    detail::macro(ParamId::macro8, "macro8", "Macro 8"),

    // Bank 1 (8..15): Oscillator A — Wavetable & Modifier
    detail::ch(ParamId::oscATable, "oscATable", "Wavetable", choices::wavetable, 1, Section::osc, 0.0f),
    detail::pct(ParamId::oscAPos, "oscAPos", "Wave Pos", 0.32f, Section::osc, 0.42f, 0.90f),
    detail::ch(ParamId::oscAModMode, "oscAModMode", "Modifier", choices::oscModMode, 1, Section::osc, 0.0f),
    detail::bip(ParamId::oscAWarp, "oscAWarp", "Warp", 0.16f, Section::osc, 0.36f, 1.2f),
    detail::pct(ParamId::oscALevel, "oscALevel", "Osc A Level", 0.85f, Section::osc, 0.0f, 0.85f),
    detail::bip(ParamId::oscAPan, "oscAPan", "Osc A Pan", 0.0f, Section::osc, 0.0f, 1.0f),
    detail::ch(ParamId::unisonVoices, "unisonVoices", "Unison", choices::unisonVoices, 1, Section::osc, 0.0f),
    detail::pct(ParamId::unisonDetune, "unisonDetune", "Detune", 0.24f, Section::osc, 0.30f, 0.85f),

    // Bank 2 (16..23): Oscillator B (Thru-Zero FM) & Strike Exciter
    detail::ch(ParamId::oscBShape, "oscBShape", "Osc B Shape", choices::oscBShape, 0, Section::osc, 0.0f),
    detail::rng(ParamId::oscBPitch, "oscBPitch", "Osc B Pitch", -24.0f, 24.0f, 12.0f, Unit::semitones, 1.0f,
                Section::osc, 0.0f, 24.0f),
    detail::rng(ParamId::oscBFine, "oscBFine", "Osc B Fine", -100.0f, 100.0f, 0.0f, Unit::cents, 1.0f, Section::osc,
                0.0f, 100.0f),
    detail::pct(ParamId::oscBFmAmt, "oscBFmAmt", "Thru-Zero FM", 0.18f, Section::osc, 0.34f, 0.90f),
    detail::pct(ParamId::oscBRingAmt, "oscBRingAmt", "Ring Mod", 0.0f, Section::osc, 0.28f, 0.90f),
    detail::pct(ParamId::oscBLevel, "oscBLevel", "Osc B Level", 0.28f, Section::osc, 0.0f, 0.85f),
    detail::ch(ParamId::strikeMode, "strikeMode", "Strike Mode", choices::strikeMode, 1, Section::osc, 0.0f),
    detail::pct(ParamId::strikeLevel, "strikeLevel", "Strike", 0.16f, Section::osc, 0.0f, 0.85f),

    // Bank 3 (24..31): Filter 1 & Inter-Stage Nonlinear Shaper
    detail::ch(ParamId::filt1Model, "filt1Model", "Filter 1 Model", choices::filt1Model, 0, Section::filter, 0.0f),
    detail::rng(ParamId::filt1Cutoff, "filt1Cutoff", "Filter 1 Cutoff", 20.0f, 20000.0f, 3800.0f, Unit::hz, 0.0f,
                Section::filter, 0.36f, 6.0f),
    detail::pct(ParamId::filt1Res, "filt1Res", "Filter 1 Res", 0.24f, Section::filter, 0.30f, 0.85f),
    detail::pct(ParamId::filt1Shape, "filt1Shape", "Filter 1 Shape", 0.35f, Section::filter, 0.36f, 0.90f),
    detail::bip(ParamId::filt1EnvAmt, "filt1EnvAmt", "Filter 1 Env", 0.32f, Section::filter, 0.30f, 1.2f),
    detail::pct(ParamId::filt1FmAmt, "filt1FmAmt", "Filter 1 FM", 0.0f, Section::filter, 0.26f, 0.85f),
    detail::ch(ParamId::driveMode, "driveMode", "Drive Mode", choices::driveMode, 1, Section::filter, 0.0f),
    detail::pct(ParamId::driveAmt, "driveAmt", "Drive", 0.18f, Section::filter, 0.28f, 0.85f),

    // Bank 4 (32..39): Filter 2, Dual Routing & Sub Anchor
    detail::ch(ParamId::filt2Model, "filt2Model", "Filter 2 Model", choices::filt2Model, 4, Section::filter, 0.0f),
    detail::rng(ParamId::filt2Cutoff, "filt2Cutoff", "Filter 2 Cutoff", 20.0f, 20000.0f, 7600.0f, Unit::hz, 0.0f,
                Section::filter, 0.36f, 6.0f),
    detail::pct(ParamId::filt2Res, "filt2Res", "Filter 2 Res", 0.16f, Section::filter, 0.28f, 0.85f),
    detail::pct(ParamId::filt2Shape, "filt2Shape", "Filter 2 Shape", 0.20f, Section::filter, 0.34f, 0.90f),
    detail::bip(ParamId::filt2EnvAmt, "filt2EnvAmt", "Filter 2 Env", 0.12f, Section::filter, 0.28f, 1.2f),
    detail::ch(ParamId::filtRouting, "filtRouting", "Filter Routing", choices::filtRouting, 0, Section::filter, 0.0f),
    detail::bip(ParamId::filtBalance, "filtBalance", "Filter Balance", 0.0f, Section::filter, 0.32f, 1.2f),
    detail::pct(ParamId::subLevel, "subLevel", "Sub Anchor", 0.0f, Section::filter, 0.0f, 0.85f),

    // Bank 5 (40..47): Amp & Filter Envelopes
    detail::rng(ParamId::ampAttack, "ampAttack", "Amp Attack", 1.0f, 6000.0f, 8.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 3.0f),
    detail::rng(ParamId::ampDecay, "ampDecay", "Amp Decay", 10.0f, 8000.0f, 680.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 2.5f),
    detail::pct(ParamId::ampSustain, "ampSustain", "Amp Sustain", 0.72f, Section::envelopes, 0.0f, 0.85f),
    detail::rng(ParamId::ampRelease, "ampRelease", "Amp Release", 10.0f, 10000.0f, 480.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::rng(ParamId::fltAttack, "fltAttack", "Filter Attack", 1.0f, 6000.0f, 5.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::rng(ParamId::fltDecay, "fltDecay", "Filter Decay", 10.0f, 8000.0f, 540.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 2.5f),
    detail::pct(ParamId::fltSustain, "fltSustain", "Filter Sustain", 0.36f, Section::envelopes, 0.0f, 0.85f),
    detail::rng(ParamId::fltRelease, "fltRelease", "Filter Release", 10.0f, 10000.0f, 420.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),

    // Bank 6 (48..55): Mod Envelope & Output Space
    detail::rng(ParamId::modAttack, "modAttack", "Mod Attack", 1.0f, 6000.0f, 12.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 3.0f),
    detail::rng(ParamId::modDecay, "modDecay", "Mod Decay", 10.0f, 8000.0f, 420.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 2.5f),
    detail::pct(ParamId::modSustain, "modSustain", "Mod Sustain", 0.0f, Section::envelopes, 0.0f, 0.85f),
    detail::rng(ParamId::modRelease, "modRelease", "Mod Release", 10.0f, 10000.0f, 350.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::pct(ParamId::chorusMix, "chorusMix", "Ensemble", 0.28f, Section::space, 0.0f, 0.90f),
    detail::pct(ParamId::phaserMix, "phaserMix", "Phaser", 0.0f, Section::space, 0.0f, 0.90f),
    detail::pct(ParamId::echoMix, "echoMix", "Crystal Echo", 0.20f, Section::space, 0.0f, 0.90f),
    detail::rng(ParamId::outputGain, "outputGain", "Output", -24.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::space, 0.0f,
                18.0f),

    // Bank 7 (56..63): Deep Space & Motion Global
    detail::pct(ParamId::chorusDepth, "chorusDepth", "Ensemble Depth", 0.45f, Section::space, 0.30f, 0.85f),
    detail::rng(ParamId::phaserRate, "phaserRate", "Phaser Rate", 0.05f, 6.0f, 0.45f, Unit::hz, 0.0f, Section::space,
                0.32f, 2.5f),
    detail::rng(ParamId::echoTime, "echoTime", "Echo Time", 40.0f, 1200.0f, 375.0f, Unit::ms, 0.0f, Section::space,
                0.0f, 2.0f),
    detail::rng(ParamId::echoFeedback, "echoFeedback", "Echo Feedback", 0.0f, 0.90f, 0.38f, Unit::percent, 1.0f,
                Section::space, 0.0f, 0.80f),
    detail::pct(ParamId::echoDiffusion, "echoDiffusion", "Diffusion", 0.48f, Section::space, 0.30f, 0.90f),
    detail::pct(ParamId::motion, "motion", "Motion", 1.0f, Section::motion, 0.0f, 1.0f),
    detail::rng(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f),
    detail::rng(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f),

    // Standard Studio Voicing
    detail::ch(ParamId::voiceMode, "voiceMode", "Voice", choices::voiceMode, 0, Section::voicing, 0.0f, false),
    detail::ch(ParamId::glideMode, "glideMode", "Portamento", choices::glideMode, 1, Section::voicing, 0.0f, false),
    detail::rng(ParamId::glideMs, "glideMs", "Glide", 0.0f, 500.0f, 15.0f, Unit::ms, 2.5f, Section::voicing, 0.0f,
                250.0f, false),
    detail::ch(ParamId::bendRange, "bendRange", "Bend", choices::bendRange, 0, Section::voicing, 0.0f, false),
    detail::rng(ParamId::octave, "octave", "Octave", -2.0f, 2.0f, 0.0f, Unit::none, 1.0f, Section::voicing, 0.0f, 0.0f,
                false, ModScale::none),
    detail::ch(ParamId::quality, "quality", "Quality", choices::quality, 1, Section::voicing, 0.0f, false),

    // Setup & Calibration
    detail::rng(ParamId::oscAOctave, "oscAOctave", "Osc A Octave", -2.0f, 2.0f, 0.0f, Unit::none, 1.0f, Section::osc,
                0.0f, 0.0f, false, ModScale::none),
    detail::tog(ParamId::oscBRatioMode, "oscBRatioMode", "FM Ratio Mode", true, Section::osc, false),
    detail::pct(ParamId::oscBFeedback, "oscBFeedback", "Osc B Feedback", 0.0f, Section::osc, 0.32f, 0.85f, false),
    detail::pct(ParamId::strikeTone, "strikeTone", "Strike Tone", 0.62f, Section::osc, 0.32f, 0.85f, false),
    detail::rng(ParamId::strikeDecay, "strikeDecay", "Strike Decay", 5.0f, 500.0f, 38.0f, Unit::ms, 0.0f, Section::osc,
                0.28f, 2.0f, false),
    detail::pct(ParamId::filt1KeyTrack, "filt1KeyTrack", "F1 Key Track", 0.65f, Section::filter, 0.0f, 1.0f, false),
    detail::pct(ParamId::filt2KeyTrack, "filt2KeyTrack", "F2 Key Track", 0.50f, Section::filter, 0.0f, 1.0f, false),
    detail::tog(ParamId::filtGainComp, "filtGainComp", "Gain Comp", true, Section::filter, false),
    detail::pct(ParamId::velToAmp, "velToAmp", "Vel to Amp", 0.65f, Section::envelopes, 0.0f, 1.0f, false),
    detail::pct(ParamId::velToFilt, "velToFilt", "Vel to Filter", 0.35f, Section::envelopes, 0.0f, 1.0f, false),
    detail::rng(ParamId::chorusRate, "chorusRate", "Ensemble Rate", 0.08f, 3.5f, 0.55f, Unit::hz, 0.0f, Section::space,
                0.0f, 2.0f, false),
    detail::rng(ParamId::phaserFeedback, "phaserFeedback", "Phaser Feedback", -0.82f, 0.82f, 0.35f, Unit::percent, 1.0f,
                Section::space, 0.0f, 0.85f, false),
    detail::tog(ParamId::echoSync, "echoSync", "Echo Sync", true, Section::space, false),
    detail::ch(ParamId::echoDiv, "echoDiv", "Echo Division", choices::echoDiv, 3, Section::space, 0.0f, false),
    detail::pct(ParamId::echoDamp, "echoDamp", "Echo Damp", 0.42f, Section::space, 0.30f, 0.85f, false),
    detail::tog(ParamId::limit, "limit", "Limiter", true, Section::space, false),
    detail::rng(ParamId::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.5f, Unit::dB, 1.0f, Section::space, 0.0f, 0.0f,
                false, ModScale::none),
    detail::tog(ParamId::touchPlay, "touchPlay", "Touch Play", false, Section::setup, false),
    detail::rng(ParamId::mod3Speed, "mod3Speed", "Mod 3 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
    detail::rng(ParamId::mod4Speed, "mod4Speed", "Mod 4 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
};
} // namespace detail

inline constexpr auto kParams = hba::core::hostTable(
    hba::core::joinRows(
        std::to_array(detail::kFixedRows),
        // 4 Motion Modulators
        detail::lane(0, {.on = 1.0f, .rate = 5, .ratio = 4}), detail::lane(1, {.rate = 7, .shape = 1, .ratio = 4}),
        detail::lane(2, {.rate = 6, .shape = 7, .ratio = 4}), detail::lane(3, {.rate = 8, .shape = 8, .ratio = 4}),
        std::array{detail::ch(ParamId::oscABank, "oscABank", "Wave Bank", choices::wavetableBank, 0, Section::osc, 0.0f,
                              false),
                   detail::rng(ParamId::refPitch, "refPitch", "A4 Pitch", 415.0f, 466.0f, 440.0f, Unit::hz, 1.0f,
                               Section::voicing, 0.0f, 0.0f, false, ModScale::none)}),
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
    return spec.kind != ParamKind::continuous || spec.id == ParamId::octave || spec.id == ParamId::oscAOctave;
}

inline float toNormalized(const ParamSpec& spec, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, spec.min, spec.max, spec.def, spec.skew, !isIntegerParam(spec));
}
inline float fromNormalized(const ParamSpec& spec, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, spec.min, spec.max, spec.def, spec.skew, !isIntegerParam(spec));
}
inline float clampValue(const ParamSpec& spec, float real) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(real))
        return spec.def;
    const float clamped = std::clamp(real, spec.min, spec.max);
    if (isIntegerParam(spec))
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
    int wavetableIndex() const noexcept HBA_NONBLOCKING {
        return choice(ParamId::oscABank) * kTablesPerBank + choice(ParamId::oscATable);
    }

    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), 0,
                          std::max(0, static_cast<int>(s.choices.size()) - 1));
    }
    bool operator==(const Params&) const = default;
};

// Osc B's pitch as a multiple of Osc A's: how many cycles it makes in one of Osc A's.
inline double oscBPerOscA(const Params& params) noexcept HBA_NONBLOCKING {
    return oscBFreqMultiplier(params[ParamId::oscBPitch], params[ParamId::oscBFine],
                              params.on(ParamId::oscBRatioMode)) /
           oscAOctaveMultiplier(params[ParamId::oscAOctave]);
}

std::string formatValue(const ParamSpec& spec, float real);
std::optional<float> parseValue(const ParamSpec& spec, std::string_view text);
std::optional<ParamId> findParam(std::string_view key);

} // namespace hl
