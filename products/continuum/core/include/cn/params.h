// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum parameter table: single source of truth for the engine, JUCE host parameters,
// studio kit UI, modulation destinations, and preset JSON.
#pragma once

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/dsp/lane_math.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace cn {

// Automatable parameters sit in banks of eight, one Push or Live Configure page each: macros; morph and transport;
// corpus and stereo; sculpture and motion; post-filter and dynamics; modes and toggles. The non-automatable setup,
// audition and modulator parameters follow.
enum class ParamId : std::uint8_t {
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    morph,
    transportShift,
    phaseCoherence,
    otSharpness,
    ampLock,
    otFormant,
    feedback,
    mix,

    corpusX,
    corpusY,
    corpusFollow,
    kernelLen,
    corpusDamp,
    cascadeBalance,
    stereoDecor,
    outputGain,

    delayWarp,
    echoRate,
    sculptSpread,
    sculptAmpWeight,
    sculptPos,
    freeze,
    sculptSync,
    motion,

    subSplit,
    transientBypass,
    transientSens,
    filterHz,
    filterRes,
    toneTilt,
    width,
    ceiling,

    engineMode,
    targetSource,
    targetBank,
    corpusWorld,
    sculptMode,
    filterMode,
    subShield,
    limit,

    captureBars,
    quality,
    auditionLoop,

    mod1On,
    mod1Mode,
    mod1Rate,
    mod1Feel,
    mod1Speed,
    mod1Swing,
    mod1Phase,
    mod1Depth,
    mod1Shape,
    mod1Hz,
    mod1Sustain,
    mod1Loop,
    mod1Follow,
    mod1Ratio,

    mod2On,
    mod2Mode,
    mod2Rate,
    mod2Feel,
    mod2Speed,
    mod2Swing,
    mod2Phase,
    mod2Depth,
    mod2Shape,
    mod2Hz,
    mod2Sustain,
    mod2Loop,
    mod2Follow,
    mod2Ratio,

    mod3On,
    mod3Mode,
    mod3Rate,
    mod3Feel,
    mod3Speed,
    mod3Swing,
    mod3Phase,
    mod3Depth,
    mod3Shape,
    mod3Hz,
    mod3Sustain,
    mod3Loop,
    mod3Follow,
    mod3Ratio,

    mod4On,
    mod4Mode,
    mod4Rate,
    mod4Feel,
    mod4Speed,
    mod4Swing,
    mod4Phase,
    mod4Depth,
    mod4Shape,
    mod4Hz,
    mod4Sustain,
    mod4Loop,
    mod4Follow,
    mod4Ratio,

    mod5On,
    mod5Mode,
    mod5Rate,
    mod5Feel,
    mod5Speed,
    mod5Swing,
    mod5Phase,
    mod5Depth,
    mod5Shape,
    mod5Hz,
    mod5Sustain,
    mod5Loop,
    mod5Follow,
    mod5Ratio,

    mod6On,
    mod6Mode,
    mod6Rate,
    mod6Feel,
    mod6Speed,
    mod6Swing,
    mod6Phase,
    mod6Depth,
    mod6Shape,
    mod6Hz,
    mod6Sustain,
    mod6Loop,
    mod6Follow,
    mod6Ratio,

    count
};

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);
inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 6;
inline constexpr int kModSlotCount = 32;
inline constexpr int kModStride = 14;
inline constexpr int kCorpusGridSize = 6;
inline constexpr int kCorpusCellCount = kCorpusGridSize * kCorpusGridSize;

enum class ModField : int {
    on = 0,
    mode = 1,
    rate = 2,
    feel = 3,
    speed = 4,
    swing = 5,
    phase = 6,
    depth = 7,
    shape = 8,
    hz = 9,
    sustain = 10,
    loop = 11,
    follow = 12,
    ratio = 13,
};

constexpr ParamId macroParam(int index) { return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + index); }

constexpr ParamId modParam(int mod, ModField field) {
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + mod * kModStride + static_cast<int>(field));
}

enum class EngineMode : int { transport = 0, corpus = 1, sculpt = 2, cascade = 3 };
enum class TargetSource : int { internal = 0, sidechain = 1, captureB = 2, sculpt = 3 };
enum class TargetBank : int {
    glassChoir = 0,
    bowedBrass = 1,
    metalGong = 2,
    vocalFormant = 3,
    neuroGrowl = 4,
    crystalBell = 5,
    foleyWood = 6,
    tapeSwarm = 7,
    harmonicOrgan = 8,
    subResonator = 9,
    count
};
enum class CorpusWorld : int {
    metals = 0,
    woods = 1,
    vocals = 2,
    glass = 3,
    foley = 4,
    springs = 5,
    caverns = 6,
    grains = 7,
    count
};
enum class SculptMode : int { groupDelay = 0, palindrome = 1, spectralEcho = 2, phaseCloud = 3 };
enum class FilterMode : int { lowpass = 0, bandpass = 1, highpass = 2, notch = 3 };
enum class CaptureBars : int { oneBar = 0, twoBars = 1, fourBars = 2 };
enum class QualityMode : int { fft1024 = 0, fft2048 = 1 };
enum class AuditionLoop : int { off = 0, neuroBass = 1, drumBreak = 2, choirPad = 3, pluckArp = 4 };

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

inline constexpr std::array<std::string_view, 2> kToggleChoices{"Off", "On"};
inline constexpr std::array<std::string_view, 4> kEngineModeChoices{"Transport", "Corpus", "Sculpt", "Cascade"};
inline constexpr std::array<std::string_view, 4> kTargetSourceChoices{"Internal", "Sidechain", "Capture B", "Sculpt"};
inline constexpr std::array<std::string_view, 10> kTargetBankChoices{
    "Glass Choir",  "Bowed Brass", "Metal Gong", "Vocal Formant",  "Neuro Growl",
    "Crystal Bell", "Foley Wood",  "Tape Swarm", "Harmonic Organ", "Sub Resonator"};
inline constexpr std::array<std::string_view, 8> kCorpusWorldChoices{"Metals", "Woods",   "Vocals",  "Glass",
                                                                     "Foley",  "Springs", "Caverns", "Grains"};
inline constexpr std::array<std::string_view, 4> kSculptModeChoices{"Group Delay", "Palindrome", "Spectral Echo",
                                                                    "Phase Cloud"};
inline constexpr std::array<std::string_view, 4> kFilterModeChoices{"Lowpass", "Bandpass", "Highpass", "Notch"};
inline constexpr std::array<std::string_view, 3> kCaptureBarChoices{"1 bar", "2 bars", "4 bars"};
inline constexpr std::array<std::string_view, 2> kQualityChoices{"1024 pt", "2048 pt"};
inline constexpr std::array<std::string_view, 5> kAuditionLoopChoices{"Off", "Neuro Bass", "Drum Break", "Choir Pad",
                                                                      "Pluck Arp"};

inline constexpr std::array<std::string_view, 5> kModModeChoices{"Sync", "Retrig", "Envelope", "Free", "Free R"};
inline constexpr std::array<std::string_view, 11> kModRateChoices{
    "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32"};
inline constexpr std::array<double, 11> kModRateQuarters{128.0, 64.0, 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125};
inline constexpr std::array<std::string_view, 3> kModFeelChoices{"Straight", "Dotted", "Triplet"};
inline constexpr std::array<std::string_view, 9> kModShapeChoices{"Sine", "Triangle", "Ramp Up", "Ramp Down", "Square",
                                                                  "S&H",  "Custom",   "Drift",   "ADSR"};
inline constexpr std::array<std::string_view, 7> kModFollowChoices{"Own",   "Mod 1", "Mod 2", "Mod 3",
                                                                   "Mod 4", "Mod 5", "Mod 6"};
inline constexpr std::array<std::string_view, 7> kModRatioChoices = hba::dsp::kLaneRatioLabels;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Unit : std::uint8_t { none, percent, ms, degrees, dB, hz, semitones, speed, cycles };
using hba::core::ModScale;

struct ParamSpec {
    std::string_view key;
    std::string_view name;
    ParamKind kind;
    float min;
    float max;
    float def;
    float skew; // 0 = true log scale (min > 0), 1 = linear, else power skew
    Unit unit;
    std::span<const std::string_view> choices;
    bool automatable = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
};

namespace detail {
constexpr ParamSpec cont(std::string_view key, std::string_view name, float min, float max, float def, float skew,
                         Unit unit, bool automatable = true, ModScale mod = ModScale::automatic,
                         float modReach = 0.0f) {
    return {key, name, ParamKind::continuous, min, max, def, skew, unit, {}, automatable, mod, modReach};
}

constexpr ParamSpec tog(std::string_view key, std::string_view name, bool def, bool automatable = true) {
    return {key,  name,       ParamKind::toggle, 0.0f,        1.0f,           def ? 1.0f : 0.0f,
            1.0f, Unit::none, kToggleChoices,    automatable, ModScale::none, 0.0f};
}

template <std::size_t N>
constexpr ParamSpec pick(std::string_view key, std::string_view name, const std::array<std::string_view, N>& choices,
                         int def, bool automatable = true) {
    return {key,
            name,
            ParamKind::choice,
            0.0f,
            static_cast<float>(N - 1),
            static_cast<float>(def),
            1.0f,
            Unit::none,
            choices,
            automatable,
            ModScale::none,
            0.0f};
}
} // namespace detail

namespace detail {
inline constexpr hba::core::LaneDesign kLaneDesign{.words = {"On", "Length", "Phase", "Depth", "Shape", "Follow",
                                                             "Ratio", "Mode", "Hz", "Sustain", "Loop", "Feel", "Speed",
                                                             "Swing"},
                                                   .hzFloor = hba::dsp::kLaneFloorHz};
inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>(kLaneDesign);
inline constexpr std::array<hba::core::LaneField, 14> kLaneOrder{
    hba::core::LaneField::on,     hba::core::LaneField::mode,    hba::core::LaneField::rate,
    hba::core::LaneField::feel,   hba::core::LaneField::speed,   hba::core::LaneField::swing,
    hba::core::LaneField::phase,  hba::core::LaneField::depth,   hba::core::LaneField::shape,
    hba::core::LaneField::hz,     hba::core::LaneField::sustain, hba::core::LaneField::loop,
    hba::core::LaneField::follow, hba::core::LaneField::ratio};

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    const auto choice = static_cast<int>(row.def);
    switch (row.field) {
    case F::on:
    case F::loop:
        return tog(row.key, row.name, row.def != 0.0f, false);
    case F::mode:
        return pick(row.key, row.name, kModModeChoices, choice, false);
    case F::rate:
        return pick(row.key, row.name, kModRateChoices, choice, false);
    case F::feel:
        return pick(row.key, row.name, kModFeelChoices, choice, false);
    case F::shape:
        return pick(row.key, row.name, kModShapeChoices, choice, false);
    case F::follow:
        return pick(row.key, row.name, kModFollowChoices, choice, false);
    case F::ratio:
        return pick(row.key, row.name, kModRatioChoices, choice, false);
    case F::speed:
        return cont(row.key, row.name, row.min, row.max, row.def, 0.0f, Unit::speed, false, ModScale::octaves, 2.0f);
    case F::swing:
        return cont(row.key, row.name, row.min, row.max, row.def, 1.0f, Unit::percent, false, ModScale::linear,
                    row.max - row.min);
    case F::phase:
        return cont(row.key, row.name, row.min, row.max, row.def, 1.0f, Unit::degrees, false, ModScale::wrap, 180.0f);
    case F::depth:
        return cont(row.key, row.name, row.min, row.max, row.def, 1.0f, Unit::percent, false, ModScale::linear, 1.0f);
    case F::hz:
        return cont(row.key, row.name, row.min, row.max, row.def, 0.0f, Unit::hz, false, ModScale::octaves, 3.0f);
    case F::sustain:
        return cont(row.key, row.name, row.min, row.max, row.def, 1.0f, Unit::percent, false, ModScale::none, 0.0f);
    }
    return {};
}

constexpr auto lane(int m, const hba::core::LaneDefaults& defaults) {
    return hba::core::writeLane<ParamSpec>(
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, kLaneOrder, defaults, kLaneDesign), laneSpec);
}
} // namespace detail

namespace detail {
inline constexpr ParamSpec kFixedRows[]{
    detail::cont("macro1", "Macro 1", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro2", "Macro 2", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro3", "Macro 3", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro4", "Macro 4", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro5", "Macro 5", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro6", "Macro 6", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro7", "Macro 7", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),
    detail::cont("macro8", "Macro 8", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::none),

    detail::cont("morph", "Morph", 0.0f, 1.0f, 0.65f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("transportShift", "Pitch Shift", -24.0f, 24.0f, 0.0f, 1.0f, Unit::semitones, true, ModScale::linear,
                 24.0f),
    detail::cont("phaseCoherence", "Coherence", 0.0f, 1.0f, 0.72f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("otSharpness", "Focus", 0.0f, 1.0f, 0.50f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("ampLock", "Amp Lock", 0.0f, 1.0f, 0.85f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("otFormant", "Formant", 0.0f, 1.0f, 0.20f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("feedback", "Bloom", 0.0f, 0.85f, 0.14f, 1.0f, Unit::percent, true, ModScale::linear, 0.85f),
    detail::cont("mix", "Mix", 0.0f, 1.0f, 1.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),

    detail::cont("corpusX", "Brightness", 0.0f, 1.0f, 0.48f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("corpusY", "Roughness", 0.0f, 1.0f, 0.32f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("corpusFollow", "Auto-Track", 0.0f, 1.0f, 0.28f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("kernelLen", "Kernel Len", 8.0f, 240.0f, 68.0f, 0.0f, Unit::ms, true, ModScale::octaves, 3.5f),
    detail::cont("corpusDamp", "Damping", 0.0f, 1.0f, 0.25f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("cascadeBalance", "Cascade", 0.0f, 1.0f, 0.50f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("stereoDecor", "Decorrelate", 0.0f, 1.0f, 0.35f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("outputGain", "Output", -24.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f),

    detail::cont("delayWarp", "Time Warp", -1.0f, 1.0f, 0.45f, 1.0f, Unit::percent, true, ModScale::linear, 1.6f),
    detail::cont("echoRate", "Echo Div", 1.0f, 16.0f, 4.0f, 0.65f, Unit::cycles, true, ModScale::linear, 8.0f),
    detail::cont("sculptSpread", "Dispersion", 0.0f, 1.0f, 0.45f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("sculptAmpWeight", "Peak Bias", 0.0f, 1.0f, 0.55f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("sculptPos", "Scrub", 0.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::tog("freeze", "Freeze", false, true),
    detail::tog("sculptSync", "Bar Sync", true, true),
    detail::cont("motion", "Motion", 0.0f, 1.0f, 1.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),

    detail::cont("subSplit", "Mono Below", 40.0f, 200.0f, 95.0f, 0.0f, Unit::hz, true, ModScale::octaves, 1.5f),
    detail::cont("transientBypass", "Trans Bypass", 0.0f, 1.0f, 0.35f, 1.0f, Unit::percent, true, ModScale::linear,
                 1.0f),
    detail::cont("transientSens", "Trans Sens", 0.0f, 1.0f, 0.55f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("filterHz", "Filter", 30.0f, 18000.0f, 14000.0f, 0.0f, Unit::hz, true, ModScale::octaves, 5.0f),
    detail::cont("filterRes", "Resonance", 0.0f, 0.90f, 0.10f, 1.0f, Unit::percent, true, ModScale::linear, 0.90f),
    detail::cont("toneTilt", "Tilt", -12.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f),
    detail::cont("width", "Width", 0.0f, 2.0f, 1.12f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, 1.0f, Unit::dB, true, ModScale::none),

    detail::pick("engineMode", "Engine", kEngineModeChoices, 0, true),
    detail::pick("targetSource", "Target", kTargetSourceChoices, 0, true),
    detail::pick("targetBank", "Target Bank", kTargetBankChoices, 0, true),
    detail::pick("corpusWorld", "Corpus World", kCorpusWorldChoices, 0, true),
    detail::pick("sculptMode", "Sculpt Mode", kSculptModeChoices, 0, true),
    detail::pick("filterMode", "Filter Mode", kFilterModeChoices, 0, true),
    detail::tog("subShield", "Sub Shield", true, true),
    detail::tog("limit", "Limiter", true, true),

    detail::pick("captureBars", "Capture Len", kCaptureBarChoices, 1, false),
    detail::pick("quality", "Quality", kQualityChoices, 1, false),
    detail::pick("auditionLoop", "Audition", kAuditionLoopChoices, 0, false),
};
} // namespace detail

inline constexpr std::array<ParamSpec, kParamCount> kParams = hba::core::joinRows(
    std::to_array(detail::kFixedRows), detail::lane(0, {.on = 1.0f, .rate = 5, .depth = 0.45f, .hz = 1.2f}),
    detail::lane(1, {.on = 1.0f, .rate = 6, .depth = 0.35f, .shape = 1, .hz = 2.4f}),
    detail::lane(2, {.rate = 4, .depth = 0.50f, .shape = 3, .hz = 0.5f}),
    detail::lane(3, {.rate = 7, .depth = 0.40f, .shape = 7, .hz = 3.0f}),
    detail::lane(4, {.rate = 8, .depth = 0.50f, .hz = 4.0f}),
    detail::lane(5, {.rate = 3, .depth = 0.50f, .shape = 6, .hz = 0.25f}));

constexpr int countAutomatable() {
    int n = 0;
    for (const auto& s : kParams)
        if (s.automatable)
            ++n;
    return n;
}
inline constexpr int kAutomatableParamCount = countAutomatable();
static_assert(kAutomatableParamCount == 48, "Continuum ships 6 exact banks of 8 automatable parameters (<= 64)");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7,
              "Macros 1-8 must occupy host slots 0-7");
static_assert(static_cast<int>(ParamId::mod2On) - static_cast<int>(ParamId::mod1On) == kModStride);
static_assert(static_cast<int>(ModField::ratio) + 1 == kModStride &&
                  static_cast<int>(ParamId::count) - static_cast<int>(ParamId::mod1On) == kModCount * kModStride,
              "Each modulator is kModStride contiguous parameters in ModField order, and the six end the table");
static_assert(
    static_cast<int>(ParamId::morph) == 8 && static_cast<int>(ParamId::corpusX) == 16 &&
        static_cast<int>(ParamId::delayWarp) == 24 && static_cast<int>(ParamId::subSplit) == 32 &&
        static_cast<int>(ParamId::engineMode) == 40 && static_cast<int>(ParamId::captureBars) == 48,
    "Automatable parameters sit in banks of eight, so every bank must start on a multiple of eight; move whole "
    "banks, not single parameters");

constexpr const ParamSpec& spec(ParamId id) { return kParams[static_cast<std::size_t>(id)]; }

struct Params {
    std::array<float, kParamCount> values{};

    static constexpr Params defaults() noexcept {
        Params p{};
        for (std::size_t i = 0; i < kParamCount; ++i)
            p.values[i] = kParams[i].def;
        return p;
    }

    constexpr float& operator[](ParamId id) noexcept { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept { return values[static_cast<std::size_t>(id)]; }

    constexpr bool on(ParamId id) const noexcept { return values[static_cast<std::size_t>(id)] >= 0.5f; }
    constexpr int choice(ParamId id) const noexcept {
        const auto& s = spec(id);
        const int v = static_cast<int>(values[static_cast<std::size_t>(id)] + 0.5f);
        const int hi = static_cast<int>(s.max + 0.5f);
        return v < 0 ? 0 : (v > hi ? hi : v);
    }
};

constexpr int fftSizeFor(const Params& params) noexcept {
    return params.choice(ParamId::quality) == static_cast<int>(QualityMode::fft1024) ? 1024 : 2048;
}

constexpr int captureBarsCount(const Params& params) noexcept {
    switch (static_cast<CaptureBars>(params.choice(ParamId::captureBars))) {
    case CaptureBars::oneBar:
        return 1;
    case CaptureBars::twoBars:
        return 2;
    case CaptureBars::fourBars:
        return 4;
    }
    return 2;
}

std::optional<ParamId> findParam(std::string_view key);
float clampValue(const ParamSpec& s, float real);
float toNormalised(const ParamSpec& s, float real);
float fromNormalised(const ParamSpec& s, float normalised);
std::string formatValue(const ParamSpec& s, float real);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace cn
