// SPDX-License-Identifier: AGPL-3.0-or-later
// Catenary canonical parameter catalog, enums, scaling, and formatting shared by Engine and UI.
#pragma once

#include "ct/nonblocking.h"

#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/control.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ct {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kFreeEgCount = 4;
inline constexpr int kMaxVoices = 12;
inline constexpr int kModalCount = 16;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t {
    macro,
    exciter,
    resonator,
    body,
    formant,
    envelopes,
    space,
    voicing,
    motion,
    gestures,
    setup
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

    // Bank 1 (8..15): Hybrid Exciter A — Physical Impulse / Bow / Blow & Unvoiced Formant Noise
    excModel,
    excForce,
    excPos,
    excHardness,
    excNoiseAmt,
    excNoiseFreq,
    excNoiseSkirt,
    excLevel,

    // Bank 2 (16..23): Exciter B — VPM + Self-Feedback & Pitch-Locked Sub Anchor
    vpmMode,
    vpmRatio,
    vpmIndex,
    vpmFeedback,
    vpmShape,
    vpmToRes,
    vpmDirect,
    subLevel,

    // Bank 3 (24..31): Resonator 1 — Dispersive Nonlinear Waveguide
    wgModel,
    wgDecay,
    wgDamp,
    wgDispersion,
    wgNonlin,
    wgCoupling,
    wgLevel,
    resRouting,

    // Bank 4 (32..39): Resonator 2 — 16-Mode Coupled 2D Modal Body & Performance Morph
    bodyMaterial,
    bodyMorph,
    bodyInharm,
    bodyDecay,
    bodyTilt,
    bodyTune,
    bodyLevel,
    morph,

    // Bank 5 (40..47): 3-Band Formant Skirt Cavity & Nonlinear Sculpt Filter
    formantMix,
    formantVowel,
    formantShift,
    formantSkirt,
    filtModel,
    filtCutoff,
    filtRes,
    filtDrive,

    // Bank 6 (48..55): Polyphonic Envelopes
    ampAttack,
    ampDecay,
    ampSustain,
    ampRelease,
    modEnvAttack,
    modEnvDecay,
    modEnvSustain,
    filtEnvAmt,

    // Bank 7 (56..63): Spatial Acoustic Chamber & Output
    roomMix,
    tankMix,
    tankSize,
    tankDecay,
    tankGlide,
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

    // Non-automatable Setup, Unison, Calibration, Morph & Free EG Gesture Looper
    unisonVoices,
    unisonDetune,
    excBurstMs,
    excNoiseKeyTrk,
    vpmRatioLock,
    vpmFine,
    subOctave,
    subWarmth,
    filtKeyTrack,
    modEnvRelease,
    velToExc,
    velToAmp,
    tankDamp,
    tankSpin,
    morphDepth,
    freeEgMode,
    freeEgLength,
    freeEgRate,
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
inline constexpr int kModFieldCount = 14;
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

enum class ExciterModel : std::uint8_t { mallet = 0, pick = 1, bow = 2, breath = 3, scrape = 4, click = 5, count = 6 };

enum class VpmMode : std::uint8_t { vpmFold = 0, feedbackOsc = 1, ringSync = 2, crossPhase = 3, count = 4 };

enum class WaveguideModel : std::uint8_t {
    pluckString = 0,
    bowedString = 1,
    openBore = 2,
    brassLip = 3,
    singleReed = 4,
    metalTube = 5,
    count = 6
};

enum class ResRouting : std::uint8_t { series = 0, parallel = 1, coupled = 2, split = 3, count = 4 };

enum class BodyMaterial : std::uint8_t {
    glassPlate = 0,
    steelSheet = 1,
    stretchedLatex = 2,
    hollowWood = 3,
    marimbaBar = 4,
    bowedBell = 5,
    quartzRod = 6,
    chladniPlate = 7,
    count = 8
};

enum class FilterModel : std::uint8_t {
    cleanLp24 = 0,
    warmLp24 = 1,
    screamLp18 = 2,
    morph12 = 3,
    bp24 = 4,
    hp24 = 5,
    notch = 6,
    bypass = 7,
    count = 8
};

enum class FreeEgMode : std::uint8_t { off = 0, oneShot = 1, loop = 2, pingPong = 3, count = 4 };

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
    bool automatable = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    float mutate = 0.0f;
    Section section = Section::exciter;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 6> excModel{"Mallet", "Pick", "Bow", "Breath", "Scrape", "Click"};
inline constexpr std::array<std::string_view, 4> vpmMode{"VPM Fold", "Feedback Osc", "Ring Sync", "Cross Phase"};
inline constexpr std::array<std::string_view, 6> wgModel{
    "Pluck String", "Bowed String", "Open Bore", "Brass Lip", "Single Reed", "Metal Tube",
};
inline constexpr std::array<std::string_view, 4> resRouting{"Series", "Parallel", "Coupled", "Split"};
inline constexpr std::array<std::string_view, 8> bodyMaterial{
    "Glass Plate", "Steel Sheet", "Stretched Latex", "Hollow Wood",
    "Marimba Bar", "Bowed Bell",  "Quartz Rod",      "Chladni Plate",
};
inline constexpr std::array<std::string_view, 8> filtModel{
    "Clean LP 24", "Warm LP 24", "Scream LP 18", "Morph 12", "BP 24", "HP 24", "Notch", "Bypass",
};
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
inline constexpr std::array<std::string_view, 4> unisonVoices{"1", "2", "3", "5"};
inline constexpr std::array<std::string_view, 2> subOctave{"-1 Oct", "-2 Oct"};
inline constexpr std::array<std::string_view, 4> freeEgMode{"Off", "One-Shot", "Loop", "Ping-Pong"};
inline constexpr std::array<std::string_view, 8> freeEgLength{
    "1/2 Bar", "1 Bar", "3/2 Bar", "2 Bars", "3 Bars", "4 Bars", "6 Bars", "8 Bars",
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
inline constexpr std::array<double, 8> kFreeEgBars{0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0};
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

// Curated musical harmonic & metallic VPM ratios indexed across -24..+24 st when Ratio Lock is on.
inline constexpr std::array<double, 15> kVpmRatios{
    0.5, 0.75, 1.0, 1.41421356, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0,
};

inline double vpmFreqMultiplier(double ratioSt, double fineCents, bool ratioLock) noexcept CT_NONBLOCKING {
    if (!ratioLock)
        return std::exp2((ratioSt + fineCents * 0.01) / 12.0);
    const double t = std::clamp((ratioSt + 24.0) / 48.0, 0.0, 1.0);
    const auto idx = static_cast<std::size_t>(std::lround(t * static_cast<double>(kVpmRatios.size() - 1u)));
    return kVpmRatios[idx] * std::exp2(fineCents / 1200.0);
}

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

} // namespace detail

#define CT_MOD_SPECS(N, ON_DEF, RATE_DEF, SHAPE_DEF)                                                                   \
    detail::tog(ParamId::mod##N##On, "mod" #N "On", "Mod " #N " On", ON_DEF, Section::motion, false),                  \
        detail::ch(ParamId::mod##N##Rate, "mod" #N "Rate", "Mod " #N " Length", choices::modRate, RATE_DEF,            \
                   Section::motion, 0.0f, false),                                                                      \
        detail::rng(ParamId::mod##N##Phase, "mod" #N "Phase", "Mod " #N " Phase", 0.0f, 360.0f, 0.0f, Unit::degrees,   \
                    1.0f, Section::motion, 0.0f, 180.0f, false),                                                       \
        detail::pct(ParamId::mod##N##Depth, "mod" #N "Depth", "Mod " #N " Depth", 1.0f, Section::motion, 0.0f, 1.0f,   \
                    false),                                                                                            \
        detail::ch(ParamId::mod##N##Shape, "mod" #N "Shape", "Mod " #N " Shape", choices::modShape, SHAPE_DEF,         \
                   Section::motion, 0.0f, false),                                                                      \
        detail::ch(ParamId::mod##N##Follow, "mod" #N "Follow", "Mod " #N " Follow", choices::modFollow, 0,             \
                   Section::motion, 0.0f, false),                                                                      \
        detail::ch(ParamId::mod##N##Ratio, "mod" #N "Ratio", "Mod " #N " Ratio", choices::modRatio, 3,                 \
                   Section::motion, 0.0f, false),                                                                      \
        detail::ch(ParamId::mod##N##Mode, "mod" #N "Mode", "Mod " #N " Mode", choices::modMode, 0, Section::motion,    \
                   0.0f, false),                                                                                       \
        detail::rng(ParamId::mod##N##Hz, "mod" #N "Hz", "Mod " #N " Rate", hba::dsp::kLaneMinHz, hba::dsp::kLaneMaxHz, \
                    hba::dsp::kLaneDefaultHz, Unit::hz, 0.0f, Section::motion, 0.0f, 2.0f, false),                     \
        detail::pct(ParamId::mod##N##Sustain, "mod" #N "Sustain", "Mod " #N " Sustain", 1.0f, Section::motion, 0.0f,   \
                    0.5f, false),                                                                                      \
        detail::tog(ParamId::mod##N##Loop, "mod" #N "Loop", "Mod " #N " Loop", false, Section::motion, false),         \
        detail::ch(ParamId::mod##N##Feel, "mod" #N "Feel", "Mod " #N " Feel", choices::modFeel, 0, Section::motion,    \
                   0.0f, false),                                                                                       \
        detail::rng(ParamId::mod##N##Swing, "mod" #N "Swing", "Mod " #N " Swing", hba::dsp::kLaneSwingMin,             \
                    hba::dsp::kLaneSwingMax, 0.5f, Unit::percent, 1.0f, Section::motion, 0.0f, 0.25f, false)

inline constexpr std::array<ParamSpec, kParamCount> kParams{{
    // Bank 0 (0..7): Performance Macros
    detail::macro(ParamId::macro1, "macro1", "Macro 1"),
    detail::macro(ParamId::macro2, "macro2", "Macro 2"),
    detail::macro(ParamId::macro3, "macro3", "Macro 3"),
    detail::macro(ParamId::macro4, "macro4", "Macro 4"),
    detail::macro(ParamId::macro5, "macro5", "Macro 5"),
    detail::macro(ParamId::macro6, "macro6", "Macro 6"),
    detail::macro(ParamId::macro7, "macro7", "Macro 7"),
    detail::macro(ParamId::macro8, "macro8", "Macro 8"),

    // Bank 1 (8..15): Hybrid Exciter A — Physical Impulse & Unvoiced Formant Noise
    detail::ch(ParamId::excModel, "excModel", "Exciter Model", choices::excModel, 0, Section::exciter, 0.0f),
    detail::mutates(0.32f, detail::pct(ParamId::excForce, "excForce", "Force", 0.72f, Section::exciter, 0.0f, 0.90f)),
    detail::mutates(0.42f, detail::rng(ParamId::excPos, "excPos", "Strike Position", 0.05f, 0.95f, 0.28f, Unit::percent,
                                       1.0f, Section::exciter, 0.0f, 0.80f)),
    detail::mutates(0.36f,
                    detail::pct(ParamId::excHardness, "excHardness", "Hardness", 0.58f, Section::exciter, 0.0f, 0.90f)),
    detail::mutates(
        0.30f, detail::pct(ParamId::excNoiseAmt, "excNoiseAmt", "Air Noise", 0.24f, Section::exciter, 0.0f, 0.85f)),
    detail::mutates(0.34f, detail::rng(ParamId::excNoiseFreq, "excNoiseFreq", "Noise Center", 200.0f, 14000.0f, 3200.0f,
                                       Unit::hz, 0.0f, Section::exciter, 0.0f, 4.0f)),
    detail::mutates(0.34f, detail::pct(ParamId::excNoiseSkirt, "excNoiseSkirt", "Noise Skirt", 0.45f, Section::exciter,
                                       0.0f, 0.85f)),
    detail::pct(ParamId::excLevel, "excLevel", "Exciter Level", 0.85f, Section::exciter, 0.0f, 0.85f),

    // Bank 2 (16..23): Exciter B — VPM + Feedback Source & Pitch-Locked Sub Anchor
    detail::ch(ParamId::vpmMode, "vpmMode", "VPM Mode", choices::vpmMode, 0, Section::exciter, 0.0f),
    detail::rng(ParamId::vpmRatio, "vpmRatio", "VPM Ratio", -24.0f, 24.0f, 12.0f, Unit::semitones, 1.0f,
                Section::exciter, 0.0f, 24.0f),
    detail::mutates(0.38f,
                    detail::pct(ParamId::vpmIndex, "vpmIndex", "VPM Index", 0.30f, Section::exciter, 0.0f, 0.95f)),
    detail::mutates(
        0.32f, detail::pct(ParamId::vpmFeedback, "vpmFeedback", "VPM Feedback", 0.16f, Section::exciter, 0.0f, 0.90f)),
    detail::mutates(0.36f,
                    detail::pct(ParamId::vpmShape, "vpmShape", "VPM Fold", 0.22f, Section::exciter, 0.0f, 0.90f)),
    detail::mutates(0.28f,
                    detail::pct(ParamId::vpmToRes, "vpmToRes", "VPM to Body", 0.65f, Section::exciter, 0.0f, 0.90f)),
    detail::mutates(0.26f,
                    detail::pct(ParamId::vpmDirect, "vpmDirect", "VPM Direct", 0.22f, Section::exciter, 0.0f, 0.85f)),
    detail::pct(ParamId::subLevel, "subLevel", "Sub Anchor", 0.0f, Section::exciter, 0.0f, 0.85f),

    // Bank 3 (24..31): Resonator 1 — Dispersive Nonlinear Waveguide
    detail::ch(ParamId::wgModel, "wgModel", "Waveguide Model", choices::wgModel, 0, Section::resonator, 0.0f),
    detail::mutates(0.28f, detail::rng(ParamId::wgDecay, "wgDecay", "Waveguide Decay", 40.0f, 16000.0f, 2400.0f,
                                       Unit::ms, 0.0f, Section::resonator, 0.0f, 3.0f)),
    detail::mutates(0.36f,
                    detail::pct(ParamId::wgDamp, "wgDamp", "Waveguide Damp", 0.34f, Section::resonator, 0.0f, 0.90f)),
    detail::mutates(0.40f, detail::pct(ParamId::wgDispersion, "wgDispersion", "Dispersion", 0.22f, Section::resonator,
                                       0.0f, 0.95f)),
    detail::mutates(0.36f,
                    detail::pct(ParamId::wgNonlin, "wgNonlin", "Loop Nonlin", 0.24f, Section::resonator, 0.0f, 0.90f)),
    detail::mutates(0.38f,
                    detail::bip(ParamId::wgCoupling, "wgCoupling", "Coupling", 0.0f, Section::resonator, 0.0f, 1.2f)),
    detail::pct(ParamId::wgLevel, "wgLevel", "Waveguide Level", 0.82f, Section::resonator, 0.0f, 0.85f),
    detail::ch(ParamId::resRouting, "resRouting", "Routing", choices::resRouting, 0, Section::resonator, 0.0f),

    // Bank 4 (32..39): Resonator 2 — 16-Mode Coupled 2D Modal Body & Performance Morph
    detail::ch(ParamId::bodyMaterial, "bodyMaterial", "Body Material", choices::bodyMaterial, 0, Section::body, 0.0f),
    detail::mutates(0.42f,
                    detail::pct(ParamId::bodyMorph, "bodyMorph", "Material Morph", 0.25f, Section::body, 0.0f, 0.95f)),
    detail::mutates(0.36f,
                    detail::bip(ParamId::bodyInharm, "bodyInharm", "Inharmonicity", 0.0f, Section::body, 0.0f, 1.2f)),
    detail::mutates(0.28f, detail::rng(ParamId::bodyDecay, "bodyDecay", "Body Decay", 40.0f, 12000.0f, 1600.0f,
                                       Unit::ms, 0.0f, Section::body, 0.0f, 3.0f)),
    detail::mutates(0.34f,
                    detail::bip(ParamId::bodyTilt, "bodyTilt", "Spectral Tilt", 0.10f, Section::body, 0.0f, 1.2f)),
    detail::rng(ParamId::bodyTune, "bodyTune", "Body Tune", -24.0f, 24.0f, 0.0f, Unit::semitones, 1.0f, Section::body,
                0.0f, 24.0f),
    detail::pct(ParamId::bodyLevel, "bodyLevel", "Body Level", 0.58f, Section::body, 0.0f, 0.85f),
    detail::mutates(0.30f, detail::pct(ParamId::morph, "morph", "Morph", 0.0f, Section::gestures, 0.0f, 1.0f)),

    // Bank 5 (40..47): 3-Band Formant Skirt Cavity & Nonlinear Sculpt Filter
    detail::mutates(
        0.32f, detail::pct(ParamId::formantMix, "formantMix", "Formant Mix", 0.28f, Section::formant, 0.0f, 0.90f)),
    detail::mutates(0.44f, detail::pct(ParamId::formantVowel, "formantVowel", "Formant Vowel", 0.35f, Section::formant,
                                       0.0f, 0.95f)),
    detail::mutates(0.34f, detail::rng(ParamId::formantShift, "formantShift", "Formant Shift", -24.0f, 24.0f, 0.0f,
                                       Unit::semitones, 1.0f, Section::formant, 0.0f, 24.0f)),
    detail::mutates(0.36f, detail::pct(ParamId::formantSkirt, "formantSkirt", "Formant Skirt", 0.48f, Section::formant,
                                       0.0f, 0.90f)),
    detail::ch(ParamId::filtModel, "filtModel", "Filter Model", choices::filtModel, 1, Section::formant, 0.0f),
    detail::mutates(0.36f, detail::rng(ParamId::filtCutoff, "filtCutoff", "Filter Cutoff", 20.0f, 20000.0f, 8500.0f,
                                       Unit::hz, 0.0f, Section::formant, 0.0f, 6.0f)),
    detail::mutates(0.30f,
                    detail::pct(ParamId::filtRes, "filtRes", "Filter Res", 0.20f, Section::formant, 0.0f, 0.85f)),
    detail::mutates(0.28f,
                    detail::pct(ParamId::filtDrive, "filtDrive", "Stage Drive", 0.16f, Section::formant, 0.0f, 0.85f)),

    // Bank 6 (48..55): Polyphonic Envelopes
    detail::rng(ParamId::ampAttack, "ampAttack", "Amp Attack", 0.5f, 6000.0f, 3.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 3.0f),
    detail::rng(ParamId::ampDecay, "ampDecay", "Amp Decay", 10.0f, 8000.0f, 850.0f, Unit::ms, 0.0f, Section::envelopes,
                0.0f, 2.5f),
    detail::pct(ParamId::ampSustain, "ampSustain", "Amp Sustain", 0.78f, Section::envelopes, 0.0f, 0.85f),
    detail::rng(ParamId::ampRelease, "ampRelease", "Amp Release", 10.0f, 10000.0f, 420.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::rng(ParamId::modEnvAttack, "modEnvAttack", "Mod Attack", 0.5f, 6000.0f, 6.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f),
    detail::rng(ParamId::modEnvDecay, "modEnvDecay", "Mod Decay", 10.0f, 8000.0f, 460.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 2.5f),
    detail::pct(ParamId::modEnvSustain, "modEnvSustain", "Mod Sustain", 0.20f, Section::envelopes, 0.0f, 0.85f),
    detail::mutates(
        0.30f, detail::bip(ParamId::filtEnvAmt, "filtEnvAmt", "Filter Env", 0.18f, Section::envelopes, 0.0f, 1.2f)),

    // Bank 7 (56..63): Spatial Acoustic Chamber & Output
    detail::pct(ParamId::roomMix, "roomMix", "Micro Room", 0.20f, Section::space, 0.0f, 0.90f),
    detail::pct(ParamId::tankMix, "tankMix", "Glide Tank", 0.18f, Section::space, 0.0f, 0.90f),
    detail::mutates(0.30f,
                    detail::pct(ParamId::tankSize, "tankSize", "Chamber Size", 0.52f, Section::space, 0.0f, 0.85f)),
    detail::mutates(0.28f, detail::rng(ParamId::tankDecay, "tankDecay", "Tank Decay", 0.0f, 0.96f, 0.54f, Unit::percent,
                                       1.0f, Section::space, 0.0f, 0.85f)),
    detail::mutates(0.30f, detail::rng(ParamId::tankGlide, "tankGlide", "Tank Glide", -12.0f, 12.0f, 0.0f,
                                       Unit::semitones, 1.0f, Section::space, 0.0f, 12.0f)),
    detail::mutates(0.26f, detail::rng(ParamId::stereoWidth, "stereoWidth", "Stereo Width", 0.0f, 2.0f, 1.15f,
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
    detail::rng(ParamId::octave, "octave", "Octave", -2.0f, 2.0f, 0.0f, Unit::none, 1.0f, Section::voicing, 0.0f, 0.0f,
                false, ModScale::none),
    detail::ch(ParamId::quality, "quality", "Quality", choices::quality, 1, Section::voicing, 0.0f, false),

    // Non-automatable Setup, Unison, Calibration, Morph & Free EG Gesture Looper
    detail::ch(ParamId::unisonVoices, "unisonVoices", "Unison", choices::unisonVoices, 0, Section::voicing, 0.0f,
               false),
    detail::mutates(0.28f, detail::pct(ParamId::unisonDetune, "unisonDetune", "Detune", 0.18f, Section::voicing, 0.0f,
                                       0.85f, false)),
    detail::mutates(0.30f, detail::rng(ParamId::excBurstMs, "excBurstMs", "Burst Time", 1.0f, 180.0f, 14.0f, Unit::ms,
                                       0.0f, Section::exciter, 0.0f, 2.5f, false)),
    detail::pct(ParamId::excNoiseKeyTrk, "excNoiseKeyTrk", "Noise KeyTrack", 0.55f, Section::exciter, 0.0f, 1.0f,
                false),
    detail::tog(ParamId::vpmRatioLock, "vpmRatioLock", "Ratio Lock", true, Section::exciter, false),
    detail::rng(ParamId::vpmFine, "vpmFine", "VPM Fine", -100.0f, 100.0f, 0.0f, Unit::cents, 1.0f, Section::exciter,
                0.0f, 100.0f, false),
    detail::ch(ParamId::subOctave, "subOctave", "Sub Octave", choices::subOctave, 0, Section::exciter, 0.0f, false),
    detail::pct(ParamId::subWarmth, "subWarmth", "Sub Warmth", 0.20f, Section::exciter, 0.0f, 0.85f, false),
    detail::pct(ParamId::filtKeyTrack, "filtKeyTrack", "Filter KeyTrack", 0.50f, Section::formant, 0.0f, 1.0f, false),
    detail::rng(ParamId::modEnvRelease, "modEnvRelease", "Mod Release", 10.0f, 10000.0f, 360.0f, Unit::ms, 0.0f,
                Section::envelopes, 0.0f, 3.0f, false),
    detail::pct(ParamId::velToExc, "velToExc", "Vel to Exciter", 0.70f, Section::envelopes, 0.0f, 1.0f, false),
    detail::pct(ParamId::velToAmp, "velToAmp", "Vel to Amp", 0.60f, Section::envelopes, 0.0f, 1.0f, false),
    detail::mutates(0.28f,
                    detail::pct(ParamId::tankDamp, "tankDamp", "Tank Damp", 0.38f, Section::space, 0.0f, 0.85f, false)),
    detail::mutates(0.28f,
                    detail::pct(ParamId::tankSpin, "tankSpin", "Tank Spin", 0.32f, Section::space, 0.0f, 0.85f, false)),
    detail::pct(ParamId::morphDepth, "morphDepth", "Morph Depth", 0.65f, Section::gestures, 0.0f, 1.0f, false),
    detail::ch(ParamId::freeEgMode, "freeEgMode", "Free EG Mode", choices::freeEgMode, 0, Section::gestures, 0.0f,
               false),
    detail::ch(ParamId::freeEgLength, "freeEgLength", "Free EG Length", choices::freeEgLength, 3, Section::gestures,
               0.0f, false),
    detail::rng(ParamId::freeEgRate, "freeEgRate", "Free EG Rate", 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f,
                Section::gestures, 0.0f, 2.0f, false),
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

    // Non-automatable 4 Shared Motion Modulators
    CT_MOD_SPECS(1, true, 5, 0),
    CT_MOD_SPECS(2, false, 7, 1),
    CT_MOD_SPECS(3, false, 6, 7),
    CT_MOD_SPECS(4, false, 8, 8),
}};

#undef CT_MOD_SPECS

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

constexpr const ParamSpec& specOf(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }

inline bool isIntegerParam(const ParamSpec& spec) noexcept CT_NONBLOCKING {
    return spec.kind != ParamKind::continuous || spec.id == ParamId::octave;
}

inline float toNormalized(const ParamSpec& spec, float real) noexcept CT_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, spec.min, spec.max, spec.def, spec.skew, !isIntegerParam(spec));
}
inline float fromNormalized(const ParamSpec& spec, float norm) noexcept CT_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, spec.min, spec.max, spec.def, spec.skew, !isIntegerParam(spec));
}
inline float clampValue(const ParamSpec& spec, float real) noexcept CT_NONBLOCKING {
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

    float& operator[](ParamId id) noexcept CT_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    float operator[](ParamId id) const noexcept CT_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    bool on(ParamId id) const noexcept CT_NONBLOCKING { return (*this)[id] >= 0.5f; }
    int choice(ParamId id) const noexcept CT_NONBLOCKING {
        const auto& s = specOf(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), 0,
                          std::max(0, static_cast<int>(s.choices.size()) - 1));
    }
};

std::string formatValue(const ParamSpec& spec, float real);
std::optional<float> parseValue(const ParamSpec& spec, std::string_view text);
std::optional<ParamId> findParam(std::string_view key);

} // namespace ct
