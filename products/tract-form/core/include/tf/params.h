// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Tract Form parameter catalog, enums, scaling, and formatting shared by Engine and UI.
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

namespace tf {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kMaxVoices = 12;
inline constexpr int kPatternSteps = 16;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t {
    macro,
    osc,
    filter,
    envelopes,
    space,
    voicing,
    motion,
    setup,
    operators,
    sequence,
    pattern
};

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

    // Articulation and spectral colour
    jaw,
    tongue,
    throat,
    focus,
    breath,
    friction,
    algorithm,
    index,
    buzz,
    air,
    width,
    attackNoise,
    metal,
    vibrato,
    sequence,
    follow,
    seqPhase,

    // Filter 1 and inter-stage shaper
    filt1Model,
    filt1Cutoff,
    filt1Res,
    filt1Shape,
    filt1EnvAmt,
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

    seqLength,
    seqMode,

    op1Center,
    op8Noise = op1Center + 8 * 5 - 1,

    patternMode,
    patternRate,
    patternLength,
    patternGate,
    patternSwing,
    step1Pitch,
    step16Velocity = step1Pitch + 2 * kPatternSteps - 1,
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
inline constexpr int kModFieldCount = 14;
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

enum class OperatorField : std::uint8_t { center, bandwidth, skirt, voiced, noise };

constexpr ParamId operatorParam(int pair, OperatorField field) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::op1Center) + 5 * pair + static_cast<int>(field));
}
static_assert(operatorParam(7, OperatorField::noise) == ParamId::op8Noise);

constexpr ParamId stepPitch(int step) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::step1Pitch) + 2 * step);
}

constexpr ParamId stepVelocity(int step) noexcept {
    return static_cast<ParamId>(static_cast<int>(stepPitch(step)) + 1);
}

constexpr ParamId macroParam(int macro) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}

using hba::dsp::dual::DriveMode;
using hba::dsp::dual::FilterModel;
using hba::dsp::dual::FilterRouting;

inline constexpr int kFilt1ModelCount = 10;
inline constexpr int kFilt2ModelCount = 11;

enum class PatternMode : std::uint8_t { off, sequence, up, down, pendulum };
enum class SequenceMode : std::uint8_t { sync, retrig, once };
enum class VoiceMode : std::uint8_t { poly = 0, mono = 1, legato = 2 };
enum class GlideMode : std::uint8_t { always = 0, legato = 1 };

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
inline constexpr std::array<std::string_view, 5> patternMode{"Off", "Sequence", "Up", "Down", "Pendulum"};
inline constexpr std::array<std::string_view, 6> patternRate{"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
inline constexpr std::array<std::string_view, 6> seqLength{"1/8", "1/4", "1/2", "1 bar", "2 bars", "4 bars"};
inline constexpr std::array<std::string_view, 3> seqMode{"Sync", "Retrig", "Once"};
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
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

inline constexpr std::array<double, 6> kPatternQuarters{1., .5, 1. / 3., .25, 1. / 6., .125};
inline constexpr std::array<int, 3> kQualityFactors{1, 2, 4};
inline constexpr std::array<float, 5> kBendSemitones{2.0f, 7.0f, 12.0f, 24.0f, 48.0f};
inline constexpr std::array<double, 9> kEchoDivQuarters{0.25, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0};
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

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

    // Articulation and spectral colour
    detail::pct(ParamId::jaw, "jaw", "Jaw", .60f, Section::osc, .28f, 1.f),
    detail::pct(ParamId::tongue, "tongue", "Tongue", .42f, Section::osc, .28f, 1.f),
    detail::pct(ParamId::throat, "throat", "Throat", .5f, Section::osc, .16f, 1.f),
    detail::pct(ParamId::focus, "focus", "Focus", .5f, Section::osc, .22f, 1.f),
    detail::pct(ParamId::breath, "breath", "Breath", .06f, Section::osc, .15f, 1.f),
    detail::pct(ParamId::friction, "friction", "Friction", .45f, Section::osc, .27f, 1.f),
    detail::pct(ParamId::algorithm, "algorithm", "Algorithm", 0.f, Section::osc, .32f, 1.f),
    detail::pct(ParamId::index, "index", "FM Index", .05f, Section::osc, .12f, 1.f),
    detail::pct(ParamId::buzz, "buzz", "Buzz", .4f, Section::osc, .18f, 1.f),
    detail::pct(ParamId::air, "air", "Air", .4f, Section::osc, .18f, 1.f),
    detail::pct(ParamId::width, "width", "Width", .3f, Section::osc, .18f, 1.f),
    detail::pct(ParamId::attackNoise, "attackNoise", "Attack noise", .2f, Section::osc, .17f, 1.f),
    detail::pct(ParamId::metal, "metal", "Metal", 0.f, Section::osc, .13f, 1.f),
    detail::pct(ParamId::vibrato, "vibrato", "Vibrato", 0.f, Section::osc, .09f, 1.f),
    detail::pct(ParamId::sequence, "sequence", "Fseq depth", 0.f, Section::sequence, 0.f, 1.f),
    detail::pct(ParamId::follow, "follow", "Sidechain", 0.f, Section::sequence, 0.f, 1.f),
    detail::pct(ParamId::seqPhase, "seqPhase", "Fseq phase", 0.f, Section::sequence, .18f, 1.f),

    // Filter 1 and inter-stage shaper
    detail::ch(ParamId::filt1Model, "filt1Model", "Filter 1 Model", choices::filt1Model, 0, Section::filter, 0.0f),
    detail::rng(ParamId::filt1Cutoff, "filt1Cutoff", "Filter 1 Cutoff", 20.0f, 20000.0f, 14000.0f, Unit::hz, 0.0f,
                Section::filter, 0.36f, 6.0f),
    detail::pct(ParamId::filt1Res, "filt1Res", "Filter 1 Res", 0.05f, Section::filter, 0.30f, 0.85f),
    detail::pct(ParamId::filt1Shape, "filt1Shape", "Filter 1 Shape", 0.35f, Section::filter, 0.36f, 0.90f),
    detail::bip(ParamId::filt1EnvAmt, "filt1EnvAmt", "Filter 1 Env", 0.f, Section::filter, 0.30f, 1.2f),
    detail::ch(ParamId::driveMode, "driveMode", "Drive Mode", choices::driveMode, 0, Section::filter, 0.0f),
    detail::pct(ParamId::driveAmt, "driveAmt", "Drive", 0.f, Section::filter, 0.28f, 0.85f),

    // Bank 4 (32..39): Filter 2, Dual Routing & Sub Anchor
    detail::ch(ParamId::filt2Model, "filt2Model", "Filter 2 Model", choices::filt2Model, 0, Section::filter, 0.0f),
    detail::rng(ParamId::filt2Cutoff, "filt2Cutoff", "Filter 2 Cutoff", 20.0f, 20000.0f, 7600.0f, Unit::hz, 0.0f,
                Section::filter, 0.36f, 6.0f),
    detail::pct(ParamId::filt2Res, "filt2Res", "Filter 2 Res", 0.16f, Section::filter, 0.28f, 0.85f),
    detail::pct(ParamId::filt2Shape, "filt2Shape", "Filter 2 Shape", 0.20f, Section::filter, 0.34f, 0.90f),
    detail::bip(ParamId::filt2EnvAmt, "filt2EnvAmt", "Filter 2 Env", 0.12f, Section::filter, 0.28f, 1.2f),
    detail::ch(ParamId::filtRouting, "filtRouting", "Filter Routing", choices::filtRouting, 0, Section::filter, 0.0f),
    detail::bip(ParamId::filtBalance, "filtBalance", "Filter Balance", 0.0f, Section::filter, 0.32f, 1.2f),
    detail::pct(ParamId::subLevel, "subLevel", "Sub Anchor", 0.24f, Section::filter, 0.0f, 0.85f),

    // Bank 5 (40..47): Amp & Filter Envelopes
    detail::rng(ParamId::ampAttack, "ampAttack", "Amp Attack", 1.0f, 6000.0f, 4.0f, Unit::ms, 0.0f, Section::envelopes,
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
    detail::pct(ParamId::chorusMix, "chorusMix", "Ensemble", 0.08f, Section::space, 0.0f, 0.90f),
    detail::pct(ParamId::phaserMix, "phaserMix", "Phaser", 0.0f, Section::space, 0.0f, 0.90f),
    detail::pct(ParamId::echoMix, "echoMix", "Crystal Echo", 0.f, Section::space, 0.0f, 0.90f),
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
    detail::pct(ParamId::filt1KeyTrack, "filt1KeyTrack", "F1 Key Track", 0.f, Section::filter, 0.0f, 1.0f, false),
    detail::pct(ParamId::filt2KeyTrack, "filt2KeyTrack", "F2 Key Track", 0.50f, Section::filter, 0.0f, 1.0f, false),
    detail::tog(ParamId::filtGainComp, "filtGainComp", "Gain Comp", true, Section::filter, false),
    detail::pct(ParamId::velToAmp, "velToAmp", "Vel to Amp", 0.65f, Section::envelopes, 0.0f, 1.0f, false),
    detail::pct(ParamId::velToFilt, "velToFilt", "Vel to Filter", 0.f, Section::envelopes, 0.0f, 1.0f, false),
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
constexpr auto stepRows(int step, std::string_view pitchKey, std::string_view pitchName, std::string_view velocityKey,
                        std::string_view velocityName) {
    return std::array{
        rng(stepPitch(step), pitchKey, pitchName, -24.f, 24.f, 0.f, Unit::semitones, 1.f, Section::pattern, 0.f, 0.f,
            false, ModScale::none),
        rng(stepVelocity(step), velocityKey, velocityName, 0.f, 1.f, 1.f, Unit::percent, 1.f, Section::pattern, 0.f,
            0.f, false, ModScale::none),
    };
}

constexpr auto pairRows(int pair, float bandwidth, std::array<std::string_view, 5> keys,
                        std::array<std::string_view, 5> names) {
    using F = OperatorField;
    constexpr auto sec = Section::operators;
    return std::array{
        rng(operatorParam(pair, F::center), keys[0], names[0], -24.f, 24.f, 0.f, Unit::semitones, 1.f, sec, .04f, 24.f,
            false),
        rng(operatorParam(pair, F::bandwidth), keys[1], names[1], 30.f, 2400.f, bandwidth, Unit::hz, 0.f, sec, .08f,
            3.f, false),
        pct(operatorParam(pair, F::skirt), keys[2], names[2], .5f, sec, .10f, 1.f, false),
        pct(operatorParam(pair, F::voiced), keys[3], names[3], .8f, sec, .12f, 1.f, false),
        pct(operatorParam(pair, F::noise), keys[4], names[4], .8f, sec, .12f, 1.f, false),
    };
}
} // namespace detail

inline constexpr auto kParams = hba::core::hostTable(
    hba::core::joinRows(
        std::to_array(detail::kFixedRows),
        // 4 Motion Modulators
        detail::lane(0, {.on = 1.0f, .rate = 5, .ratio = 4}), detail::lane(1, {.rate = 7, .shape = 1, .ratio = 4}),
        detail::lane(2, {.rate = 6, .shape = 7, .ratio = 4}), detail::lane(3, {.rate = 8, .shape = 8, .ratio = 4}),
        std::array{
            detail::ch(ParamId::seqLength, "seqLength", "Fseq length", choices::seqLength, 3, Section::sequence, 0.f,
                       false),
            detail::ch(ParamId::seqMode, "seqMode", "Fseq mode", choices::seqMode, 0, Section::sequence, 0.f, false)},
        detail::pairRows(0, 85.f, {"op1Center", "op1Bandwidth", "op1Skirt", "op1Voiced", "op1Noise"},
                         {"Op 1 Center", "Op 1 Bandwidth", "Op 1 Skirt", "Op 1 Voiced", "Op 1 Noise"}),
        detail::pairRows(1, 110.f, {"op2Center", "op2Bandwidth", "op2Skirt", "op2Voiced", "op2Noise"},
                         {"Op 2 Center", "Op 2 Bandwidth", "Op 2 Skirt", "Op 2 Voiced", "Op 2 Noise"}),
        detail::pairRows(2, 145.f, {"op3Center", "op3Bandwidth", "op3Skirt", "op3Voiced", "op3Noise"},
                         {"Op 3 Center", "Op 3 Bandwidth", "Op 3 Skirt", "Op 3 Voiced", "Op 3 Noise"}),
        detail::pairRows(3, 200.f, {"op4Center", "op4Bandwidth", "op4Skirt", "op4Voiced", "op4Noise"},
                         {"Op 4 Center", "Op 4 Bandwidth", "Op 4 Skirt", "Op 4 Voiced", "Op 4 Noise"}),
        detail::pairRows(4, 290.f, {"op5Center", "op5Bandwidth", "op5Skirt", "op5Voiced", "op5Noise"},
                         {"Op 5 Center", "Op 5 Bandwidth", "Op 5 Skirt", "Op 5 Voiced", "Op 5 Noise"}),
        detail::pairRows(5, 405.f, {"op6Center", "op6Bandwidth", "op6Skirt", "op6Voiced", "op6Noise"},
                         {"Op 6 Center", "Op 6 Bandwidth", "Op 6 Skirt", "Op 6 Voiced", "Op 6 Noise"}),
        detail::pairRows(6, 600.f, {"op7Center", "op7Bandwidth", "op7Skirt", "op7Voiced", "op7Noise"},
                         {"Op 7 Center", "Op 7 Bandwidth", "Op 7 Skirt", "Op 7 Voiced", "Op 7 Noise"}),
        detail::pairRows(7, 850.f, {"op8Center", "op8Bandwidth", "op8Skirt", "op8Voiced", "op8Noise"},
                         {"Op 8 Center", "Op 8 Bandwidth", "Op 8 Skirt", "Op 8 Voiced", "Op 8 Noise"}),
        std::array{
            detail::ch(ParamId::patternMode, "patternMode", "Pattern", choices::patternMode, 0, Section::pattern, 0.f,
                       false),
            detail::ch(ParamId::patternRate, "patternRate", "Pattern rate", choices::patternRate, 3, Section::pattern,
                       0.f, false),
            detail::rng(ParamId::patternLength, "patternLength", "Pattern length", 1.f, 16.f, 16.f, Unit::none, 1.f,
                        Section::pattern, 0.f, 0.f, false, ModScale::none),
            detail::rng(ParamId::patternGate, "patternGate", "Pattern gate", .1f, 1.f, .72f, Unit::percent, 1.f,
                        Section::pattern, 0.f, 0.f, false, ModScale::none),
            detail::rng(ParamId::patternSwing, "patternSwing", "Pattern swing", 0.f, .6f, 0.f, Unit::percent, 1.f,
                        Section::pattern, 0.f, 0.f, false, ModScale::none),
        },
        detail::stepRows(0, "step1Pitch", "Step 1 Pitch", "step1Velocity", "Step 1 Velocity"),
        detail::stepRows(1, "step2Pitch", "Step 2 Pitch", "step2Velocity", "Step 2 Velocity"),
        detail::stepRows(2, "step3Pitch", "Step 3 Pitch", "step3Velocity", "Step 3 Velocity"),
        detail::stepRows(3, "step4Pitch", "Step 4 Pitch", "step4Velocity", "Step 4 Velocity"),
        detail::stepRows(4, "step5Pitch", "Step 5 Pitch", "step5Velocity", "Step 5 Velocity"),
        detail::stepRows(5, "step6Pitch", "Step 6 Pitch", "step6Velocity", "Step 6 Velocity"),
        detail::stepRows(6, "step7Pitch", "Step 7 Pitch", "step7Velocity", "Step 7 Velocity"),
        detail::stepRows(7, "step8Pitch", "Step 8 Pitch", "step8Velocity", "Step 8 Velocity"),
        detail::stepRows(8, "step9Pitch", "Step 9 Pitch", "step9Velocity", "Step 9 Velocity"),
        detail::stepRows(9, "step10Pitch", "Step 10 Pitch", "step10Velocity", "Step 10 Velocity"),
        detail::stepRows(10, "step11Pitch", "Step 11 Pitch", "step11Velocity", "Step 11 Velocity"),
        detail::stepRows(11, "step12Pitch", "Step 12 Pitch", "step12Velocity", "Step 12 Velocity"),
        detail::stepRows(12, "step13Pitch", "Step 13 Pitch", "step13Velocity", "Step 13 Velocity"),
        detail::stepRows(13, "step14Pitch", "Step 14 Pitch", "step14Velocity", "Step 14 Velocity"),
        detail::stepRows(14, "step15Pitch", "Step 15 Pitch", "step15Velocity", "Step 15 Velocity"),
        detail::stepRows(15, "step16Pitch", "Step 16 Pitch", "step16Velocity", "Step 16 Velocity")),
    {"quality", "touchPlay"});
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
    return spec.kind != ParamKind::continuous || spec.id == ParamId::octave || spec.id == ParamId::patternLength ||
           (spec.id >= ParamId::step1Pitch && spec.id <= ParamId::step16Velocity &&
            (static_cast<int>(spec.id) - static_cast<int>(ParamId::step1Pitch)) % 2 == 0);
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

    bool operator==(const Params&) const = default;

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
};

std::string formatValue(const ParamSpec& spec, float real);
std::optional<float> parseValue(const ParamSpec& spec, std::string_view text);
std::optional<ParamId> findParam(std::string_view key);

} // namespace tf
