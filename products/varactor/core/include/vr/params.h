// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor canonical parameter catalog, enums, scaling, and formatting shared by Engine, UI, and Host.
#pragma once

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

namespace vr {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kMaxVoices = 12;
inline constexpr int kSeqMaxSteps = 32;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t { macro, osc, fold, lpg, acid, envelopes, seq, space, voicing, motion, setup };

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

    // Bank 1 (8..15): Complex Oscillator (West Coast + JP-8000 Feedback Osc)
    oscShape,
    oscSym,
    modRatio,
    fmIndex,
    xmodMode,
    fbAmount,
    modLevel,
    subLevel,

    // Bank 2 (16..23): ADAA2 Wavefolder & Nord Overdrive
    foldModel,
    foldAmount,
    foldSym,
    foldTone,
    foldMix,
    overdrive,
    noiseLevel,
    unisonDetune,

    // Bank 3 (24..31): Nonlinear CdS Vactrol Low-Pass Gate
    lpgMode,
    lpgCutoff,
    lpgStrike,
    lpgDecay,
    lpgRes,
    lpgDamp,
    lpgEnvAmt,
    circuitRoute,

    // Bank 4 (32..39): Diode-Acid & Nord Bass-Compensated Filter
    acidModel,
    acidCutoff,
    acidRes,
    acidEnvAmt,
    acidAccent,
    acidDrive,
    acidKeytrack,
    acidMix,

    // Bank 5 (40..47): Polyphonic Envelopes & Pitch Punch
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    modAttack,
    modDecay,
    modSustain,
    pitchPunch,

    // Bank 6 (48..55): Polymetric Sequencer & Arpeggiator
    seqMode,
    seqRate,
    arpPattern,
    arpOctaves,
    seqSwing,
    seqGate,
    seqSlideTime,
    seqLockDepth,

    // Bank 7 (56..63): Dimension Chorus, Ping-Pong Delay, Dark Space & Output
    chorusMix,
    delayMix,
    delayTime,
    delayFb,
    spaceMix,
    stereoWidth,
    motion,
    outputGain,

    // Non-automatable Standard Studio Voicing (hba::kit::Voicing)
    voiceMode,
    glideMode,
    glideMs,
    bendRange,
    octave,
    quality,

    // Non-automatable Setup, Calibration, Polymetry & Motion Speeds
    unisonVoices,
    modRatioLock,
    modFine,
    subOctave,
    modRelease,
    velToLpg,
    velToAcid,
    seqPitchLen,
    seqLockLen,
    seqTranspose,
    seqLatch,
    delayFreeMs,
    delayPingPong,
    spaceDecay,
    subMonoLock,
    limit,
    ceiling,
    touchPlay,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    // Non-automatable 4 Shared Motion Modulators (13 fields each; Speeds live above)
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
inline constexpr int kAutomatableCount = 64;
static_assert(kAutomatableCount <= 64, "Live and Push expose at most 64 automatable host parameters");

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
        return static_cast<ParamId>(static_cast<int>(ParamId::mod1Speed) + m);
    }
    const int f = static_cast<int>(field);
    const int index = f < static_cast<int>(ModField::speed) ? f : f - 1;
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + m * kModParamStride + index);
}

constexpr ParamId macroParam(int macro) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}

enum class OscShape : std::uint8_t { sine = 0, triangle = 1, saw = 2, pulse = 3, feedback = 4, count = 5 };
enum class XModMode : std::uint8_t { tzFm = 0, sync = 1, ring = 2, feedback = 3, dualFold = 4, count = 5 };
enum class FoldModel : std::uint8_t {
    buchla5 = 0,
    sineFold = 1,
    waveWrap = 2,
    asymPinch = 3,
    chebyshev = 4,
    count = 5
};
enum class LpgMode : std::uint8_t { both = 0, lp = 1, vca = 2, ping = 3, count = 4 };
enum class CircuitRoute : std::uint8_t { lpgToAcid = 0, acidToLpg = 1, parallel = 2, splitSub = 3, count = 4 };
enum class AcidModel : std::uint8_t {
    acid18 = 0,
    nord24 = 1,
    liquid12 = 2,
    acidBp = 3,
    notchMorph = 4,
    bypass = 5,
    count = 6
};
enum class SeqMode : std::uint8_t { off = 0, seq = 1, arp = 2, arpLock = 3, count = 4 };
enum class ArpPattern : std::uint8_t {
    up = 0,
    down = 1,
    upDown = 2,
    random = 3,
    chord = 4,
    order = 5,
    acid = 6,
    count = 7
};
enum class VoiceMode : std::uint8_t { poly = 0, para = 1, mono = 2, legato = 3, count = 4 };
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
    bool automatable = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    float mutate = 0.0f;
    Section section = Section::osc;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 5> oscShape{"Sine", "Triangle", "Saw", "Pulse", "Feedback"};
inline constexpr std::array<std::string_view, 5> xmodMode{"TZ-FM", "Sync", "Ring", "Feedback", "Dual-Fold"};
inline constexpr std::array<std::string_view, 5> foldModel{
    "Five-Cell", "Sine Fold", "WaveWrap", "Asym Pinch", "Chebyshev",
};
inline constexpr std::array<std::string_view, 4> lpgMode{"Both", "LP", "VCA", "Ping"};
inline constexpr std::array<std::string_view, 4> circuitRoute{
    "LPG -> Acid",
    "Acid -> LPG",
    "Parallel",
    "Split Sub",
};
inline constexpr std::array<std::string_view, 6> acidModel{
    "Acid 18", "Ladder 24", "Liquid 12", "Acid BP", "Notch Morph", "Bypass",
};
inline constexpr std::array<std::string_view, 4> seqMode{"Off", "Seq", "Arp", "Arp+Lock"};
inline constexpr std::array<std::string_view, 8> seqRate{
    "1/4", "1/8", "1/8D", "1/8T", "1/16", "1/16D", "1/16T", "1/32",
};
inline constexpr std::array<std::string_view, 7> arpPattern{
    "Up", "Down", "Up-Down", "Random", "Chord", "Order", "Acid",
};
inline constexpr std::array<std::string_view, 4> arpOctaves{"1 Oct", "2 Oct", "3 Oct", "4 Oct"};
inline constexpr std::array<std::string_view, 8> delayTime{
    "1/16", "1/8", "1/8D", "1/4", "1/4D", "1/8T", "1/2", "Free",
};
inline constexpr std::array<std::string_view, 4> voiceMode{"Poly", "Para", "Mono", "Legato"};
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
inline constexpr std::array<std::string_view, 5> octave{"-2 oct", "-1 oct", "0 oct", "+1 oct", "+2 oct"};
inline constexpr std::array<std::string_view, 3> quality{"1\xc3\x97", "2\xc3\x97", "4\xc3\x97"};
inline constexpr std::array<std::string_view, 4> unisonVoices{"1", "2", "3", "5"};
inline constexpr std::array<std::string_view, 2> subOctave{"-1 Oct", "-2 Oct"};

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
inline constexpr std::array<double, 8> kSeqRateQuarters{
    1.0, 0.5, 0.75, 1.0 / 3.0, 0.25, 0.375, 1.0 / 6.0, 0.125,
};
// The tempos a host's transport can reach the engine with, which the sequence, the lanes and the delay all follow.
inline constexpr double kMinBpm = 20.0;
inline constexpr double kMaxBpm = 400.0;
inline constexpr std::array<double, 7> kDelaySyncQuarters{
    0.25, 0.5, 0.75, 1.0, 1.5, 1.0 / 3.0, 2.0,
};
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

// Musical harmonic & West Coast bell ratios spanning -24 st (0.25x) to +24 st (4.0x) when Mod Ratio Lock is enabled.
inline constexpr std::array<double, 13> kModRatios{
    0.25, 0.5, 0.75, 1.0, 1.25, 1.41421356, 1.5, 2.0, 2.5, 2.756, 3.0, 3.5, 4.0,
};

inline double modFreqMultiplier(double ratioSt, double fineCents, bool ratioLock) noexcept HBA_NONBLOCKING {
    const double rawRatio = std::exp2(ratioSt / 12.0);
    const double fineMult = std::exp2(fineCents / 1200.0);
    if (!ratioLock)
        return rawRatio * fineMult;
    // Snap to the nearest harmonic / West Coast bell ratio in log-frequency space so 0 st -> 1x, +12 st -> 2x, +19 st
    // -> 3x!
    double best = kModRatios[0];
    double bestDist = std::abs(std::log2(rawRatio / best));
    for (std::size_t i = 1; i < kModRatios.size(); ++i) {
        const double d = std::abs(std::log2(rawRatio / kModRatios[i]));
        if (d < bestDist) {
            bestDist = d;
            best = kModRatios[i];
        }
    }
    return best * fineMult;
}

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
            .automatable = true,
            .mod = ModScale::none,
            .section = Section::macro};
}

constexpr ParamSpec pct(ParamId id, std::string_view key, std::string_view name, float def, Section sec,
                        float mut = 0.0f, float reach = 0.0f, bool autoFlag = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .def = def,
            .unit = Unit::percent,
            .automatable = autoFlag,
            .modReach = reach,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec bip(ParamId id, std::string_view key, std::string_view name, float def, Section sec,
                        float mut = 0.0f, float reach = 0.0f, bool autoFlag = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = -1.0f,
            .max = 1.0f,
            .def = def,
            .unit = Unit::percent,
            .automatable = autoFlag,
            .modReach = reach,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec rng(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                        Unit unit, float skew, Section sec, float mut = 0.0f, float reach = 0.0f, bool autoFlag = true,
                        ModScale mod = ModScale::automatic) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = min,
            .max = max,
            .def = def,
            .unit = unit,
            .skew = skew,
            .automatable = autoFlag,
            .mod = mod,
            .modReach = reach,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec ch(ParamId id, std::string_view key, std::string_view name, std::span<const std::string_view> list,
                       int defIdx, Section sec, float mut = 0.0f, bool autoFlag = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::choice,
            .min = 0.0f,
            .max = static_cast<float>(list.size() - 1u),
            .def = static_cast<float>(defIdx),
            .choices = list,
            .automatable = autoFlag,
            .mod = ModScale::none,
            .mutate = mut,
            .section = sec};
}

constexpr ParamSpec tog(ParamId id, std::string_view key, std::string_view name, bool defOn, Section sec,
                        bool autoFlag = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .min = 0.0f,
            .max = 1.0f,
            .def = defOn ? 1.0f : 0.0f,
            .choices = choices::offOn,
            .automatable = autoFlag,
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
        s.modReach = 0.25f;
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

    // Bank 1 (8..15): Complex Oscillator
    detail::ch(ParamId::oscShape, "oscShape", "Carrier Shape", choices::oscShape, 1, Section::osc, 0.0f),
    detail::mutates(0.34f, detail::pct(ParamId::oscSym, "oscSym", "Symmetry", 0.50f, Section::osc, 0.0f, 0.90f)),
    detail::rng(ParamId::modRatio, "modRatio", "Mod Ratio", -24.0f, 24.0f, 12.0f, Unit::semitones, 1.0f, Section::osc,
                0.0f, 24.0f),
    detail::mutates(0.38f, detail::pct(ParamId::fmIndex, "fmIndex", "FM Index", 0.24f, Section::osc, 0.0f, 0.95f)),
    detail::ch(ParamId::xmodMode, "xmodMode", "X-Mod Mode", choices::xmodMode, 0, Section::osc, 0.0f),
    detail::mutates(0.34f, detail::pct(ParamId::fbAmount, "fbAmount", "Feedback", 0.16f, Section::osc, 0.0f, 0.90f)),
    detail::mutates(0.30f, detail::pct(ParamId::modLevel, "modLevel", "Mod Mix", 0.15f, Section::osc, 0.0f, 0.85f)),
    detail::mutates(0.24f, detail::pct(ParamId::subLevel, "subLevel", "Sub Level", 0.25f, Section::osc, 0.0f, 0.85f)),

    // Bank 2 (16..23): ADAA2 Wavefolder & Pre-Drive
    detail::ch(ParamId::foldModel, "foldModel", "Fold Model", choices::foldModel, 0, Section::fold, 0.0f),
    detail::mutates(0.42f,
                    detail::pct(ParamId::foldAmount, "foldAmount", "Fold Depth", 0.32f, Section::fold, 0.0f, 0.95f)),
    detail::mutates(0.36f, detail::bip(ParamId::foldSym, "foldSym", "Fold Bias", 0.0f, Section::fold, 0.0f, 1.2f)),
    detail::mutates(0.34f, detail::bip(ParamId::foldTone, "foldTone", "Fold Tilt", 0.08f, Section::fold, 0.0f, 1.2f)),
    detail::mutates(0.26f, detail::pct(ParamId::foldMix, "foldMix", "Fold Mix", 0.78f, Section::fold, 0.0f, 0.85f)),
    detail::mutates(0.30f,
                    detail::pct(ParamId::overdrive, "overdrive", "Overdrive", 0.18f, Section::fold, 0.0f, 0.85f)),
    detail::mutates(0.22f,
                    detail::pct(ParamId::noiseLevel, "noiseLevel", "Noise Burst", 0.0f, Section::fold, 0.0f, 0.85f)),
    detail::mutates(0.28f,
                    detail::pct(ParamId::unisonDetune, "unisonDetune", "Detune", 0.18f, Section::fold, 0.0f, 0.85f)),

    // Bank 3 (24..31): Nonlinear CdS Vactrol Low-Pass Gate
    detail::ch(ParamId::lpgMode, "lpgMode", "LPG Mode", choices::lpgMode, 0, Section::lpg, 0.0f),
    detail::mutates(0.36f, detail::rng(ParamId::lpgCutoff, "lpgCutoff", "Vactrol Offset", 30.0f, 20000.0f, 1800.0f,
                                       Unit::hz, 0.0f, Section::lpg, 0.0f, 5.0f)),
    detail::mutates(0.34f,
                    detail::pct(ParamId::lpgStrike, "lpgStrike", "LED Strike", 0.68f, Section::lpg, 0.0f, 0.95f)),
    detail::mutates(0.32f, detail::rng(ParamId::lpgDecay, "lpgDecay", "CdS Decay", 15.0f, 2400.0f, 260.0f, Unit::ms,
                                       0.0f, Section::lpg, 0.0f, 3.0f)),
    detail::mutates(0.30f, detail::pct(ParamId::lpgRes, "lpgRes", "LPG Bloom", 0.22f, Section::lpg, 0.0f, 0.85f)),
    detail::mutates(0.32f, detail::pct(ParamId::lpgDamp, "lpgDamp", "Trap Damp", 0.30f, Section::lpg, 0.0f, 0.85f)),
    detail::mutates(0.32f, detail::bip(ParamId::lpgEnvAmt, "lpgEnvAmt", "LPG Env", 0.48f, Section::lpg, 0.0f, 1.2f)),
    detail::ch(ParamId::circuitRoute, "circuitRoute", "Circuit Route", choices::circuitRoute, 0, Section::lpg, 0.0f),

    // Bank 4 (32..39): Diode-Acid & Nord Bass-Compensated Filter
    detail::ch(ParamId::acidModel, "acidModel", "Filter Model", choices::acidModel, 0, Section::acid, 0.0f),
    detail::mutates(0.38f, detail::rng(ParamId::acidCutoff, "acidCutoff", "Acid Cutoff", 20.0f, 20000.0f, 3200.0f,
                                       Unit::hz, 0.0f, Section::acid, 0.0f, 6.0f)),
    detail::mutates(0.34f, detail::pct(ParamId::acidRes, "acidRes", "Acid Res", 0.32f, Section::acid, 0.0f, 0.85f)),
    detail::mutates(0.34f,
                    detail::bip(ParamId::acidEnvAmt, "acidEnvAmt", "Acid Env", 0.36f, Section::acid, 0.0f, 1.2f)),
    detail::mutates(0.30f, detail::pct(ParamId::acidAccent, "acidAccent", "Accent", 0.45f, Section::acid, 0.0f, 0.90f)),
    detail::mutates(0.30f,
                    detail::pct(ParamId::acidDrive, "acidDrive", "Diode Drive", 0.24f, Section::acid, 0.0f, 0.85f)),
    detail::pct(ParamId::acidKeytrack, "acidKeytrack", "Key Track", 0.45f, Section::acid, 0.0f, 1.0f),
    detail::pct(ParamId::acidMix, "acidMix", "Filter Mix", 1.0f, Section::acid, 0.0f, 0.85f),

    // Bank 5 (40..47): Polyphonic Envelopes & Pitch Punch
    detail::rng(ParamId::ampAttack, "ampAttack", "Amp Attack", 0.5f, 6000.0f, 2.5f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 3.0f),
    detail::rng(ParamId::ampDecay, "ampDecay", "Amp Decay", 10.0f, 8000.0f, 520.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 2.5f),
    detail::pct(ParamId::ampSustain, "ampSustain", "Amp Sustain", 0.72f, Section::envelopes, 0.0f, 0.85f),
    detail::rng(ParamId::ampRelease, "ampRelease", "Amp Release", 10.0f, 10000.0f, 240.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::rng(ParamId::modAttack, "modAttack", "Mod Attack", 0.5f, 6000.0f, 3.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 3.0f),
    detail::rng(ParamId::modDecay, "modDecay", "Mod Decay", 10.0f, 8000.0f, 280.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 2.5f),
    detail::pct(ParamId::modSustain, "modSustain", "Mod Sustain", 0.15f, Section::envelopes, 0.0f, 0.85f),
    detail::mutates(0.18f, detail::rng(ParamId::pitchPunch, "pitchPunch", "Pitch Punch", -24.0f, 24.0f, 0.0f,
                                       Unit::semitones, 1.0f, Section::envelopes, 0.0f, 24.0f)),

    // Bank 6 (48..55): Polymetric Sequencer & Arpeggiator
    detail::ch(ParamId::seqMode, "seqMode", "Seq Mode", choices::seqMode, 0, Section::seq, 0.0f),
    detail::ch(ParamId::seqRate, "seqRate", "Seq Rate", choices::seqRate, 4, Section::seq, 0.0f),
    detail::ch(ParamId::arpPattern, "arpPattern", "Arp Pattern", choices::arpPattern, 0, Section::seq, 0.0f),
    detail::ch(ParamId::arpOctaves, "arpOctaves", "Arp Octaves", choices::arpOctaves, 1, Section::seq, 0.0f),
    detail::pct(ParamId::seqSwing, "seqSwing", "Swing", 0.0f, Section::seq, 0.0f, 0.50f),
    detail::rng(ParamId::seqGate, "seqGate", "Step Gate", 0.05f, 1.0f, 0.55f, Unit::percent, 1.0f, Section::seq, 0.0f,
                0.85f),
    detail::rng(ParamId::seqSlideTime, "seqSlideTime", "Slide Time", 5.0f, 350.0f, 65.0f, Unit::ms, 0.0f, Section::seq,
                0.0f, 2.5f),
    detail::pct(ParamId::seqLockDepth, "seqLockDepth", "Lock Depth", 0.85f, Section::seq, 0.0f, 1.0f),

    // Bank 7 (56..63): Dimension Chorus, Ping-Pong Delay, Dark Chamber & Master
    detail::mutates(0.24f,
                    detail::pct(ParamId::chorusMix, "chorusMix", "Dimension", 0.22f, Section::space, 0.0f, 0.90f)),
    detail::mutates(0.22f, detail::pct(ParamId::delayMix, "delayMix", "Delay Mix", 0.20f, Section::space, 0.0f, 0.90f)),
    detail::ch(ParamId::delayTime, "delayTime", "Delay Time", choices::delayTime, 2, Section::space, 0.0f),
    detail::mutates(0.24f, detail::rng(ParamId::delayFb, "delayFb", "Delay Feedback", 0.0f, 0.92f, 0.42f, Unit::percent,
                                       1.0f, Section::space, 0.0f, 0.85f)),
    detail::mutates(0.22f,
                    detail::pct(ParamId::spaceMix, "spaceMix", "Dark Space", 0.18f, Section::space, 0.0f, 0.90f)),
    detail::mutates(0.22f, detail::rng(ParamId::stereoWidth, "stereoWidth", "Stereo Width", 0.0f, 2.0f, 1.15f,
                                       Unit::percent, 1.0f, Section::space, 0.0f, 1.0f)),
    detail::pct(ParamId::motion, "motion", "Motion", 1.0f, Section::motion, 0.0f, 1.0f),
    detail::rng(ParamId::outputGain, "outputGain", "Output", -24.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::space, 0.0f,
                18.0f),

    // Non-automatable Standard Studio Voicing
    detail::ch(ParamId::voiceMode, "voiceMode", "Voice", choices::voiceMode, 0, Section::voicing, 0.0f, false),
    detail::ch(ParamId::glideMode, "glideMode", "Portamento", choices::glideMode, 1, Section::voicing, 0.0f, false),
    detail::rng(ParamId::glideMs, "glideMs", "Glide", 0.0f, 500.0f, 14.0f, Unit::ms, 2.5f, Section::voicing, 0.0f,
                250.0f, false),
    detail::ch(ParamId::bendRange, "bendRange", "Bend", choices::bendRange, 0, Section::voicing, 0.0f, false),
    detail::ch(ParamId::octave, "octave", "Octave", choices::octave, 2, Section::voicing, 0.0f, false),
    detail::ch(ParamId::quality, "quality", "Quality", choices::quality, 1, Section::voicing, 0.0f, false),

    // Non-automatable Setup, Calibration, Polymetry & Motion Speeds
    detail::ch(ParamId::unisonVoices, "unisonVoices", "Unison", choices::unisonVoices, 0, Section::voicing, 0.0f,
               false),
    detail::tog(ParamId::modRatioLock, "modRatioLock", "Ratio Lock", true, Section::osc, false),
    detail::rng(ParamId::modFine, "modFine", "Mod Fine", -100.0f, 100.0f, 0.0f, Unit::cents, 1.0f, Section::osc, 0.0f,
                100.0f, false),
    detail::ch(ParamId::subOctave, "subOctave", "Sub Octave", choices::subOctave, 0, Section::osc, 0.0f, false),
    detail::rng(ParamId::modRelease, "modRelease", "Mod Release", 10.0f, 10000.0f, 240.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f, false),
    detail::pct(ParamId::velToLpg, "velToLpg", "Vel to LPG", 0.65f, Section::envelopes, 0.0f, 1.0f, false),
    detail::pct(ParamId::velToAcid, "velToAcid", "Vel to Acid", 0.45f, Section::envelopes, 0.0f, 1.0f, false),
    detail::rng(ParamId::seqPitchLen, "seqPitchLen", "Pitch Steps", 1.0f, 32.0f, 16.0f, Unit::none, 1.0f, Section::seq,
                0.0f, 0.0f, false, ModScale::none),
    detail::rng(ParamId::seqLockLen, "seqLockLen", "Lock Steps", 1.0f, 32.0f, 16.0f, Unit::none, 1.0f, Section::seq,
                0.0f, 0.0f, false, ModScale::none),
    detail::rng(ParamId::seqTranspose, "seqTranspose", "Seq Transpose", -24.0f, 24.0f, 0.0f, Unit::semitones, 1.0f,
                Section::seq, 0.0f, 0.0f, false, ModScale::none),
    detail::tog(ParamId::seqLatch, "seqLatch", "Latch", false, Section::seq, false),
    detail::rng(ParamId::delayFreeMs, "delayFreeMs", "Delay Free", 20.0f, 1200.0f, 280.0f, Unit::ms, 0.0f,
                Section::space, 0.0f, 2.0f, false),
    detail::tog(ParamId::delayPingPong, "delayPingPong", "Ping-Pong", true, Section::space, false),
    detail::mutates(0.22f, detail::rng(ParamId::spaceDecay, "spaceDecay", "Space Decay", 0.0f, 0.95f, 0.55f,
                                       Unit::percent, 1.0f, Section::space, 0.0f, 0.85f, false)),
    detail::tog(ParamId::subMonoLock, "subMonoLock", "Sub Mono", true, Section::space, false),
    detail::tog(ParamId::limit, "limit", "Limiter", true, Section::space, false),
    detail::rng(ParamId::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.5f, Unit::dB, 1.0f, Section::space, 0.0f, 0.0f,
                false, ModScale::none),
    detail::tog(ParamId::touchPlay, "touchPlay", "Touch Play", false, Section::setup, false),
    detail::rng(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
    detail::rng(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
    detail::rng(ParamId::mod3Speed, "mod3Speed", "Mod 3 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
    detail::rng(ParamId::mod4Speed, "mod4Speed", "Mod 4 Speed", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, Section::motion,
                0.0f, 2.0f, false),
};

} // namespace detail

inline constexpr std::array<ParamSpec, kParamCount> kParams =
    hba::core::joinRows(std::to_array(detail::kFixedRows),
                        // Non-automatable 4 Shared Motion Modulators
                        detail::lane(0, {.on = 1.0f, .rate = 5}), detail::lane(1, {.rate = 7, .shape = 1}),
                        detail::lane(2, {.rate = 6, .shape = 7}), detail::lane(3, {.rate = 8, .shape = 8}));

static_assert(
    [] {
        int n = 0;
        for (std::size_t i = 0; i < kParamCount; ++i) {
            if (static_cast<std::size_t>(kParams[i].id) != i)
                return false;
            if (kParams[i].automatable)
                ++n;
        }
        return n == kAutomatableCount;
    }(),
    "kParams order and kAutomatableCount must match");

constexpr const ParamSpec& spec(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }
constexpr const ParamSpec& specOf(ParamId id) noexcept { return spec(id); }

inline bool isIntegerParam(const ParamSpec& s) noexcept HBA_NONBLOCKING {
    return s.kind != ParamKind::continuous || s.id == ParamId::seqPitchLen || s.id == ParamId::seqLockLen ||
           s.id == ParamId::seqTranspose;
}

inline float toNormalized(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, !isIntegerParam(s));
}
inline float fromNormalized(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, !isIntegerParam(s));
}
inline float clampValue(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(real))
        return s.def;
    const float clamped = std::clamp(real, s.min, s.max);
    if (isIntegerParam(s))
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
        const auto& s = specOf(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), 0,
                          std::max(0, static_cast<int>(s.choices.size()) - 1));
    }
};

std::string formatValue(const ParamSpec& s, float real);
std::optional<float> parseValue(const ParamSpec& s, std::string_view text);
std::optional<ParamId> findParam(std::string_view key);

} // namespace vr
