// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Apside canonical parameter catalog, enums, scaling, and formatting shared by Engine and UI.
#pragma once

#include <hba/core/automation.h>
#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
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

namespace aps {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kMaxVoices = 12;
inline constexpr int kSpeciesCount = 8;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t { macro, orbit, bridge, tone, envelopes, space, voicing, motion, setup };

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

    // Bank 1 (8..15): 4D Limit-Cycle Oscillator ("Orbit")
    oscSpecies,
    pinch,
    bifurcate,
    torus,
    catchAmt,
    oscLevel,
    unisonVoices,
    unisonDetune,

    // Bank 2 (16..23): Real-Time Neural Jawari Curved-Bridge Contact Filter ("Bridge")
    jawariPress,
    jawariCurve,
    jawariYield,
    jawariRecoil,
    jawariHz,
    jawariSpan,
    jawariDrive,
    jawariMix,

    // Bank 3 (24..31): Per-Voice Tone Sculpt, Sub Anchor & Bridge Coupling ("Tone")
    toneModel,
    toneCutoff,
    toneRes,
    toneEnvAmt,
    jawariEnvAmt,
    subLevel,
    subOctave,
    jawariTilt,

    // Bank 4 (32..39): Amp & Bridge Envelopes ("Envelopes")
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    brgAttack,
    brgDecay,
    brgSustain,
    brgRelease,

    // Bank 5 (40..47): Mod Envelope & Output Space ("Space")
    modAttack,
    modDecay,
    modSustain,
    modRelease,
    chorusMix,
    echoMix,
    monoBelow,
    outputGain,

    // Bank 6 (48..55): Deep Space, Key-Tracking & External Bridge Feed
    chorusDepth,
    echoTime,
    echoFeedback,
    echoDiffusion,
    jawariKeyTrack,
    extInput,
    subToBridge,
    unisonSpread,

    // Bank 7 (56..63): Oscillator Octave, Expression & Motion Global
    oscOctave,
    toneKeyTrack,
    velToAmp,
    velToBridge,
    motion,
    mod1Speed,
    mod2Speed,
    echoDamp,

    // Standard Studio Voicing (hba::kit::Voicing)
    voiceMode,
    glideMode,
    glideMs,
    bendRange,
    octave,
    quality,

    // Setup & Calibration
    chorusRate,
    echoSync,
    echoDiv,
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

enum class Species : std::uint8_t {
    neuroFracture = 0,
    sirenVocal = 1,
    glassTorus = 2,
    acidFold = 3,
    brassLip = 4,
    hollowReed = 5,
    plasmaSync = 6,
    subTurbine = 7,
    count = 8
};

enum class ToneModel : std::uint8_t { lp24 = 0, lp12 = 1, bp12 = 2, hp12 = 3, notch = 4, bypass = 5, count = 6 };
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
    Section section = Section::orbit;
    bool automatable = true;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, kSpeciesCount> species{
    "Neuro Fracture", "Siren Vocal", "Glass Torus", "Acid Fold",
    "Brass Lip",      "Hollow Reed", "Plasma Sync", "Sub Turbine",
};
inline constexpr std::array<std::string_view, 4> unisonVoices{"1", "2", "3", "5"};
inline constexpr std::array<std::string_view, 6> toneModel{"LP 24", "LP 12", "BP 12", "HP 12", "Notch", "Bypass"};
inline constexpr std::array<std::string_view, 2> subOctave{"-1 Oct", "0 Oct"};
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

    // Bank 1 (8..15): 4D Limit-Cycle Oscillator
    detail::ch(ParamId::oscSpecies, "oscSpecies", "Species", choices::species, 0, Section::orbit, 0.0f),
    detail::pct(ParamId::pinch, "pinch", "Pinch", 0.34f, Section::orbit, 0.38f, 0.90f),
    detail::pct(ParamId::bifurcate, "bifurcate", "Bifurcate", 0.18f, Section::orbit, 0.34f, 0.90f),
    detail::pct(ParamId::torus, "torus", "Torus", 0.12f, Section::orbit, 0.30f, 0.90f),
    detail::pct(ParamId::catchAmt, "catchAmt", "Catch", 0.24f, Section::orbit, 0.30f, 0.90f),
    detail::pct(ParamId::oscLevel, "oscLevel", "Orbit Level", 0.85f, Section::orbit, 0.0f, 0.85f),
    detail::ch(ParamId::unisonVoices, "unisonVoices", "Unison", choices::unisonVoices, 0, Section::orbit, 0.0f),
    detail::pct(ParamId::unisonDetune, "unisonDetune", "Detune", 0.24f, Section::orbit, 0.28f, 0.85f),

    // Bank 2 (16..23): Neural Jawari Curved-Bridge Contact Filter
    detail::pct(ParamId::jawariPress, "jawariPress", "Press", 0.32f, Section::bridge, 0.34f, 0.90f),
    detail::pct(ParamId::jawariCurve, "jawariCurve", "Curve", 0.42f, Section::bridge, 0.34f, 0.90f),
    detail::pct(ParamId::jawariYield, "jawariYield", "Yield", 0.32f, Section::bridge, 0.30f, 0.90f),
    detail::pct(ParamId::jawariRecoil, "jawariRecoil", "Recoil", 0.30f, Section::bridge, 0.30f, 0.90f),
    detail::rng(ParamId::jawariHz, "jawariHz", "Recoil Hz", 80.0f, 3600.0f, 680.0f, Unit::hz, 0.0f, Section::bridge,
                0.32f, 4.0f),
    detail::pct(ParamId::jawariSpan, "jawariSpan", "Span", 0.46f, Section::bridge, 0.28f, 0.90f),
    detail::pct(ParamId::jawariDrive, "jawariDrive", "Bridge Drive", 0.28f, Section::bridge, 0.28f, 0.85f),
    detail::pct(ParamId::jawariMix, "jawariMix", "Bridge Mix", 1.0f, Section::bridge, 0.0f, 0.90f),

    // Bank 3 (24..31): Tone Sculpt, Sub Anchor & Bridge Coupling
    detail::ch(ParamId::toneModel, "toneModel", "Tone Filter", choices::toneModel, 0, Section::tone, 0.0f),
    detail::rng(ParamId::toneCutoff, "toneCutoff", "Tone Cutoff", 20.0f, 20000.0f, 8200.0f, Unit::hz, 0.0f,
                Section::tone, 0.34f, 6.0f),
    detail::pct(ParamId::toneRes, "toneRes", "Tone Res", 0.16f, Section::tone, 0.28f, 0.85f),
    detail::bip(ParamId::toneEnvAmt, "toneEnvAmt", "Tone Env", 0.24f, Section::tone, 0.28f, 1.2f),
    detail::bip(ParamId::jawariEnvAmt, "jawariEnvAmt", "Bridge Env", 0.22f, Section::bridge, 0.28f, 1.2f),
    detail::pct(ParamId::subLevel, "subLevel", "Sub Anchor", 0.20f, Section::tone, 0.0f, 0.85f),
    detail::ch(ParamId::subOctave, "subOctave", "Sub Octave", choices::subOctave, 0, Section::tone, 0.0f),
    detail::bip(ParamId::jawariTilt, "jawariTilt", "Bridge Tilt", 0.18f, Section::bridge, 0.26f, 1.0f),

    // Bank 4 (32..39): Amp & Bridge Envelopes
    detail::rng(ParamId::ampAttack, "ampAttack", "Amp Attack", 1.0f, 6000.0f, 6.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 3.0f),
    detail::rng(ParamId::ampDecay, "ampDecay", "Amp Decay", 10.0f, 8000.0f, 640.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 2.5f),
    detail::pct(ParamId::ampSustain, "ampSustain", "Amp Sustain", 0.76f, Section::envelopes, 0.0f, 0.85f),
    detail::rng(ParamId::ampRelease, "ampRelease", "Amp Release", 10.0f, 10000.0f, 380.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::rng(ParamId::brgAttack, "brgAttack", "Bridge Attack", 1.0f, 6000.0f, 4.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::rng(ParamId::brgDecay, "brgDecay", "Bridge Decay", 10.0f, 8000.0f, 480.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 2.5f),
    detail::pct(ParamId::brgSustain, "brgSustain", "Bridge Sustain", 0.30f, Section::envelopes, 0.0f, 0.85f),
    detail::rng(ParamId::brgRelease, "brgRelease", "Bridge Release", 10.0f, 10000.0f, 340.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),

    // Bank 5 (40..47): Mod Envelope & Output Space
    detail::rng(ParamId::modAttack, "modAttack", "Mod Attack", 1.0f, 6000.0f, 14.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 3.0f),
    detail::rng(ParamId::modDecay, "modDecay", "Mod Decay", 10.0f, 8000.0f, 420.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 2.5f),
    detail::pct(ParamId::modSustain, "modSustain", "Mod Sustain", 0.0f, Section::envelopes, 0.0f, 0.85f),
    detail::rng(ParamId::modRelease, "modRelease", "Mod Release", 10.0f, 10000.0f, 320.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::pct(ParamId::chorusMix, "chorusMix", "Ensemble", 0.16f, Section::space, 0.0f, 0.90f),
    detail::pct(ParamId::echoMix, "echoMix", "Crystal Echo", 0.18f, Section::space, 0.0f, 0.90f),
    detail::rng(ParamId::monoBelow, "monoBelow", "Mono Below", 20.0f, 300.0f, 110.0f, Unit::hz, 0.0f, Section::space,
                0.0f, 2.0f),
    detail::rng(ParamId::outputGain, "outputGain", "Output", -24.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::space, 0.0f,
                18.0f),

    // Bank 6 (48..55): Deep Space, Bridge Tracking & Sidechain
    detail::pct(ParamId::chorusDepth, "chorusDepth", "Ensemble Depth", 0.42f, Section::space, 0.26f, 0.85f),
    detail::rng(ParamId::echoTime, "echoTime", "Echo Time", 40.0f, 1200.0f, 375.0f, Unit::ms, 0.0f, Section::space,
                0.0f, 2.0f),
    detail::rng(ParamId::echoFeedback, "echoFeedback", "Echo Feedback", 0.0f, 0.90f, 0.36f, Unit::percent, 1.0f,
                Section::space, 0.0f, 0.80f),
    detail::pct(ParamId::echoDiffusion, "echoDiffusion", "Diffusion", 0.46f, Section::space, 0.26f, 0.90f),
    detail::pct(ParamId::jawariKeyTrack, "jawariKeyTrack", "Bridge Key Track", 0.55f, Section::bridge, 0.0f, 1.0f),
    detail::pct(ParamId::extInput, "extInput", "External Feed", 0.0f, Section::bridge, 0.0f, 0.90f),
    detail::tog(ParamId::subToBridge, "subToBridge", "Sub To Bridge", false, Section::tone),
    detail::pct(ParamId::unisonSpread, "unisonSpread", "Unison Spread", 0.68f, Section::orbit, 0.26f, 0.90f),

    // Bank 7 (56..63): Oscillator Octave, Expression & Motion Global
    detail::rng(ParamId::oscOctave, "oscOctave", "Orbit Octave", -2.0f, 2.0f, 0.0f, Unit::none, 1.0f, Section::orbit,
                0.0f, 0.0f, true, ModScale::none),
    detail::pct(ParamId::toneKeyTrack, "toneKeyTrack", "Tone Key Track", 0.50f, Section::tone, 0.0f, 1.0f),
    detail::pct(ParamId::velToAmp, "velToAmp", "Vel to Amp", 0.62f, Section::envelopes, 0.0f, 1.0f),
    detail::pct(ParamId::velToBridge, "velToBridge", "Vel to Bridge", 0.38f, Section::envelopes, 0.0f, 1.0f),
    detail::pct(ParamId::motion, "motion", "Motion", 1.0f, Section::motion, 0.0f, 1.0f),
    detail::rng(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f),
    detail::rng(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f),
    detail::pct(ParamId::echoDamp, "echoDamp", "Echo Damp", 0.42f, Section::space, 0.26f, 0.85f),

    // Standard Studio Voicing
    detail::ch(ParamId::voiceMode, "voiceMode", "Voice", choices::voiceMode, 0, Section::voicing, 0.0f, false),
    detail::ch(ParamId::glideMode, "glideMode", "Portamento", choices::glideMode, 1, Section::voicing, 0.0f, false),
    detail::rng(ParamId::glideMs, "glideMs", "Glide", 0.0f, 500.0f, 18.0f, Unit::ms, 2.5f, Section::voicing, 0.0f,
                250.0f, false),
    detail::ch(ParamId::bendRange, "bendRange", "Bend", choices::bendRange, 0, Section::voicing, 0.0f, false),
    detail::rng(ParamId::octave, "octave", "Octave", -2.0f, 2.0f, 0.0f, Unit::none, 1.0f, Section::voicing, 0.0f, 0.0f,
                false, ModScale::none),
    detail::ch(ParamId::quality, "quality", "Quality", choices::quality, 1, Section::voicing, 0.0f, false),

    // Setup & Calibration
    detail::rng(ParamId::chorusRate, "chorusRate", "Ensemble Rate", 0.08f, 3.5f, 0.55f, Unit::hz, 0.0f, Section::space,
                0.0f, 2.0f, false),
    detail::tog(ParamId::echoSync, "echoSync", "Echo Sync", true, Section::space, false),
    detail::ch(ParamId::echoDiv, "echoDiv", "Echo Division", choices::echoDiv, 3, Section::space, 0.0f, false),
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
        std::array{detail::rng(ParamId::refPitch, "refPitch", "A4 Pitch", 415.0f, 466.0f, 440.0f, Unit::hz, 1.0f,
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
    return spec.kind != ParamKind::continuous || spec.id == ParamId::octave || spec.id == ParamId::oscOctave;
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

} // namespace aps
