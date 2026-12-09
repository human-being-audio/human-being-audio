// SPDX-License-Identifier: AGPL-3.0-or-later
// Aperture's single parameter table: engine Params, JUCE host parameters, editor labels, presets,
// parameter reference JSON and modulation destinations all derive from kParams.
//
// Host bank order (48 automatable parameters, six banks of eight for Push / Ableton Live):
//   Bank 1 (0..7)  : macro1..macro8
//   Bank 2 (8..15) : Envelope & Dark Velvet Noise chamber (dvnLength, shape, darkness, dvnDensity,
//                    preDelay, choke, chokeTime, balance)
//   Bank 3 (16..23): Nonlinear Shimmer & Doppler FDN chamber (size, decay, diffusion, doppler,
//                    shimmer, shimmerShift, drive, freeze)
//   Bank 4 (24..31): Tone, Guardrails & Output (lowCut, highCut, tilt, width, shield, duck, mix, outputGain)
//   Bank 5 (32..39): Motion, FDN Modulation & Follower (motion, modDepth, modRate, envSens, mod1..4Speed)
//   Bank 6 (40..47): Acoustic Architecture & Sync (geometry, decayTilt, dvnSync, dvnBeats,
//                    preDelaySync, preDelayBeats, midiDoor, shimmerSpread)
#pragma once

#include "ap/nonblocking.h"

#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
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

namespace ap {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t { macro, envelope, space, shimmer, tone, output, motion, setup };

enum class ParamId : std::uint8_t {
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    dvnLength,
    shape,
    darkness,
    dvnDensity,
    preDelay,
    choke,
    chokeTime,
    balance,

    size,
    decay,
    diffusion,
    doppler,
    shimmer,
    shimmerShift,
    drive,
    freeze,

    lowCut,
    highCut,
    tilt,
    width,
    shield,
    duck,
    mix,
    outputGain,

    motion,
    modDepth,
    modRate,
    envSens,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    geometry,
    decayTilt,
    dvnSync,
    dvnBeats,
    preDelaySync,
    preDelayBeats,
    midiDoor,
    shimmerSpread,

    subLock,
    mixLock,
    envSource,
    envAttack,
    envRelease,
    inputGain,
    limit,
    ceiling,
    glide,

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

inline constexpr int kParamCount = static_cast<int>(ParamId::count);
inline constexpr int kAutomatableCount = 48;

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
    float skew = 1.0f; // 0 = logarithmic
    std::span<const std::string_view> choices{};
    bool automatable = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    Section section = Section::space;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 5> shimmerShift{"+12 st", "+7 st", "-12 st", "Oct+5th", "Sub+Oct"};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};
inline constexpr std::array<std::string_view, 4> geometry{"Chamber", "Plate", "Cathedral", "Harmonic"};
inline constexpr std::array<std::string_view, 9> dvnBeats{"1/16", "1/16.", "1/8",   "1/8.",  "1/4",
                                                          "1/4.", "1/2",   "1 Bar", "2 Bars"};
inline constexpr std::array<std::string_view, 8> preDelayBeats{"1/64",  "1/32", "1/32.", "1/16",
                                                               "1/16.", "1/8",  "1/8.",  "1/4"};
inline constexpr std::array<std::string_view, 3> midiDoor{"Off", "Gate", "Choke"};

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

enum class ShimmerShift : std::uint8_t { octUp, fifthUp, octDown, octFifth, subOct };
enum class EnvSource : std::uint8_t { input, sidechain };
enum class FdnGeometry : std::uint8_t { chamber, plate, cathedral, harmonic };
enum class MidiDoor : std::uint8_t { off, gate, choke };
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

// Time to travel 90% of the step: ln(10) one-pole time constants.
inline constexpr double kFollowerTimeConstants = 2.302585092994046;

namespace detail {
constexpr ParamSpec amount(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                           float reach = 0.0f) {
    return {
        .id = id, .key = key, .name = name, .def = def, .unit = Unit::percent, .modReach = reach, .section = section};
}
constexpr ParamSpec bipolar(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                            float reach = 0.0f) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = -1.0f,
            .def = def,
            .unit = Unit::percent,
            .modReach = reach,
            .section = section};
}
constexpr ParamSpec ranged(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                           Unit unit, float skew, Section section, float reach = 0.0f, bool automatable = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = min,
            .max = max,
            .def = def,
            .unit = unit,
            .skew = skew,
            .automatable = automatable,
            .modReach = reach,
            .section = section};
}
constexpr ParamSpec toggleSpec(ParamId id, std::string_view key, std::string_view name, bool def, Section section,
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
constexpr ParamSpec choiceSpec(ParamId id, std::string_view key, std::string_view name, int def,
                               std::span<const std::string_view> labels, Section section, bool automatable = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::choice,
            .max = static_cast<float>(labels.size() - 1),
            .def = static_cast<float>(def),
            .choices = labels,
            .automatable = automatable,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec macroSpec(ParamId id, std::string_view key, std::string_view name) {
    return {
        .id = id, .key = key, .name = name, .unit = Unit::percent, .mod = ModScale::none, .section = Section::macro};
}
constexpr ParamSpec speedSpec(ParamId id, std::string_view key, std::string_view name) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = hba::dsp::kLaneSpeedMin,
            .max = hba::dsp::kLaneSpeedMax,
            .def = 1.0f,
            .unit = Unit::ratio,
            .skew = 0.0f,
            .modReach = 2.0f,
            .section = Section::motion};
}
} // namespace detail

#define AP_MOD_PARAMS(N, K, L)                                                                                         \
    ParamSpec{ParamId::mod##N##On,                                                                                     \
              "mod" K "On",                                                                                            \
              "Mod " L " On",                                                                                          \
              ParamKind::toggle,                                                                                       \
              0.0f,                                                                                                    \
              1.0f,                                                                                                    \
              1.0f,                                                                                                    \
              Unit::none,                                                                                              \
              1.0f,                                                                                                    \
              choices::offOn,                                                                                          \
              false,                                                                                                   \
              ModScale::none,                                                                                          \
              0.0f,                                                                                                    \
              ModTiming::block,                                                                                        \
              Section::motion},                                                                                        \
        ParamSpec{ParamId::mod##N##Rate,                                                                               \
                  "mod" K "Rate",                                                                                      \
                  "Mod " L " Length",                                                                                  \
                  ParamKind::choice,                                                                                   \
                  0.0f,                                                                                                \
                  static_cast<float>(choices::modRate.size() - 1),                                                     \
                  9.0f,                                                                                                \
                  Unit::none,                                                                                          \
                  1.0f,                                                                                                \
                  choices::modRate,                                                                                    \
                  false,                                                                                               \
                  ModScale::none,                                                                                      \
                  0.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Phase,                                                                              \
                  "mod" K "Phase",                                                                                     \
                  "Mod " L " Phase",                                                                                   \
                  ParamKind::continuous,                                                                               \
                  0.0f,                                                                                                \
                  360.0f,                                                                                              \
                  0.0f,                                                                                                \
                  Unit::degrees,                                                                                       \
                  1.0f,                                                                                                \
                  {},                                                                                                  \
                  false,                                                                                               \
                  ModScale::wrap,                                                                                      \
                  360.0f,                                                                                              \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Depth,                                                                              \
                  "mod" K "Depth",                                                                                     \
                  "Mod " L " Depth",                                                                                   \
                  ParamKind::continuous,                                                                               \
                  0.0f,                                                                                                \
                  1.0f,                                                                                                \
                  1.0f,                                                                                                \
                  Unit::percent,                                                                                       \
                  1.0f,                                                                                                \
                  {},                                                                                                  \
                  false,                                                                                               \
                  ModScale::linear,                                                                                    \
                  1.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Shape,                                                                              \
                  "mod" K "Shape",                                                                                     \
                  "Mod " L " Shape",                                                                                   \
                  ParamKind::choice,                                                                                   \
                  0.0f,                                                                                                \
                  static_cast<float>(choices::modShape.size() - 1),                                                    \
                  0.0f,                                                                                                \
                  Unit::none,                                                                                          \
                  1.0f,                                                                                                \
                  choices::modShape,                                                                                   \
                  false,                                                                                               \
                  ModScale::none,                                                                                      \
                  0.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Follow,                                                                             \
                  "mod" K "Follow",                                                                                    \
                  "Mod " L " Follow",                                                                                  \
                  ParamKind::choice,                                                                                   \
                  0.0f,                                                                                                \
                  static_cast<float>(choices::modFollow.size() - 1),                                                   \
                  0.0f,                                                                                                \
                  Unit::none,                                                                                          \
                  1.0f,                                                                                                \
                  choices::modFollow,                                                                                  \
                  false,                                                                                               \
                  ModScale::none,                                                                                      \
                  0.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Ratio,                                                                              \
                  "mod" K "Ratio",                                                                                     \
                  "Mod " L " Ratio",                                                                                   \
                  ParamKind::choice,                                                                                   \
                  0.0f,                                                                                                \
                  static_cast<float>(choices::modRatio.size() - 1),                                                    \
                  3.0f,                                                                                                \
                  Unit::none,                                                                                          \
                  1.0f,                                                                                                \
                  choices::modRatio,                                                                                   \
                  false,                                                                                               \
                  ModScale::none,                                                                                      \
                  0.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Mode,                                                                               \
                  "mod" K "Mode",                                                                                      \
                  "Mod " L " Mode",                                                                                    \
                  ParamKind::choice,                                                                                   \
                  0.0f,                                                                                                \
                  static_cast<float>(choices::modMode.size() - 1),                                                     \
                  0.0f,                                                                                                \
                  Unit::none,                                                                                          \
                  1.0f,                                                                                                \
                  choices::modMode,                                                                                    \
                  false,                                                                                               \
                  ModScale::none,                                                                                      \
                  0.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Hz,                                                                                 \
                  "mod" K "Hz",                                                                                        \
                  "Mod " L " Rate",                                                                                    \
                  ParamKind::continuous,                                                                               \
                  0.05f,                                                                                               \
                  static_cast<float>(hba::dsp::kLaneMaxHz),                                                            \
                  1.0f,                                                                                                \
                  Unit::hz,                                                                                            \
                  0.0f,                                                                                                \
                  {},                                                                                                  \
                  false,                                                                                               \
                  ModScale::octaves,                                                                                   \
                  4.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Sustain,                                                                            \
                  "mod" K "Sustain",                                                                                   \
                  "Mod " L " Sustain",                                                                                 \
                  ParamKind::continuous,                                                                               \
                  0.0f,                                                                                                \
                  1.0f,                                                                                                \
                  1.0f,                                                                                                \
                  Unit::percent,                                                                                       \
                  1.0f,                                                                                                \
                  {},                                                                                                  \
                  false,                                                                                               \
                  ModScale::linear,                                                                                    \
                  1.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Loop,                                                                               \
                  "mod" K "Loop",                                                                                      \
                  "Mod " L " Loop",                                                                                    \
                  ParamKind::toggle,                                                                                   \
                  0.0f,                                                                                                \
                  1.0f,                                                                                                \
                  0.0f,                                                                                                \
                  Unit::none,                                                                                          \
                  1.0f,                                                                                                \
                  choices::offOn,                                                                                      \
                  false,                                                                                               \
                  ModScale::none,                                                                                      \
                  0.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec{ParamId::mod##N##Feel,                                                                               \
                  "mod" K "Feel",                                                                                      \
                  "Mod " L " Feel",                                                                                    \
                  ParamKind::choice,                                                                                   \
                  0.0f,                                                                                                \
                  static_cast<float>(choices::modFeel.size() - 1),                                                     \
                  0.0f,                                                                                                \
                  Unit::none,                                                                                          \
                  1.0f,                                                                                                \
                  choices::modFeel,                                                                                    \
                  false,                                                                                               \
                  ModScale::none,                                                                                      \
                  0.0f,                                                                                                \
                  ModTiming::block,                                                                                    \
                  Section::motion},                                                                                    \
        ParamSpec {                                                                                                    \
        ParamId::mod##N##Swing, "mod" K "Swing", "Mod " L " Swing", ParamKind::continuous,                             \
            static_cast<float>(hba::dsp::kLaneSwingMin), static_cast<float>(hba::dsp::kLaneSwingMax),                  \
            static_cast<float>(hba::dsp::kLaneSwingMin), Unit::percent, 1.0f, {}, false, ModScale::linear, 0.25f,      \
            ModTiming::block, Section::motion                                                                          \
    }

inline constexpr std::array<ParamSpec, kParamCount> kParams{{
    detail::macroSpec(ParamId::macro1, "macro1", "Macro 1"),
    detail::macroSpec(ParamId::macro2, "macro2", "Macro 2"),
    detail::macroSpec(ParamId::macro3, "macro3", "Macro 3"),
    detail::macroSpec(ParamId::macro4, "macro4", "Macro 4"),
    detail::macroSpec(ParamId::macro5, "macro5", "Macro 5"),
    detail::macroSpec(ParamId::macro6, "macro6", "Macro 6"),
    detail::macroSpec(ParamId::macro7, "macro7", "Macro 7"),
    detail::macroSpec(ParamId::macro8, "macro8", "Macro 8"),

    // Bank 2: Envelope & Dark Velvet Noise chamber
    detail::ranged(ParamId::dvnLength, "dvnLength", "Window", 60.0f, 2000.0f, 480.0f, Unit::ms, 0.0f, Section::envelope,
                   3.0f),
    detail::bipolar(ParamId::shape, "shape", "Shape", 0.0f, Section::envelope, 2.0f),
    detail::amount(ParamId::darkness, "darkness", "Darkness", 0.35f, Section::envelope, 1.0f),
    detail::amount(ParamId::dvnDensity, "dvnDensity", "Density", 0.65f, Section::envelope, 1.0f),
    detail::ranged(ParamId::preDelay, "preDelay", "Pre-Delay", 0.0f, 250.0f, 14.0f, Unit::ms, 2.0f, Section::envelope,
                   125.0f),
    detail::toggleSpec(ParamId::choke, "choke", "Choke", false, Section::envelope),
    detail::ranged(ParamId::chokeTime, "chokeTime", "Door", 2.0f, 120.0f, 12.0f, Unit::ms, 0.0f, Section::envelope,
                   3.0f),
    detail::bipolar(ParamId::balance, "balance", "Balance", 0.0f, Section::envelope, 2.0f),

    // Bank 3: Nonlinear Shimmer & Doppler FDN chamber
    detail::ranged(ParamId::size, "size", "Size", 0.20f, 3.00f, 1.00f, Unit::ratio, 0.0f, Section::space, 2.0f),
    detail::ranged(ParamId::decay, "decay", "Decay", 150.0f, 24000.0f, 2400.0f, Unit::ms, 0.0f, Section::space, 4.0f),
    detail::amount(ParamId::diffusion, "diffusion", "Diffusion", 0.78f, Section::space, 1.0f),
    detail::amount(ParamId::doppler, "doppler", "Doppler", 0.25f, Section::space, 1.0f),
    detail::amount(ParamId::shimmer, "shimmer", "Shimmer", 0.0f, Section::shimmer, 1.0f),
    detail::choiceSpec(ParamId::shimmerShift, "shimmerShift", "Interval", 0, choices::shimmerShift, Section::shimmer),
    detail::amount(ParamId::drive, "drive", "Drive", 0.12f, Section::shimmer, 1.0f),
    detail::toggleSpec(ParamId::freeze, "freeze", "Freeze", false, Section::space),

    // Bank 4: Tone, Guardrails & Output
    detail::ranged(ParamId::lowCut, "lowCut", "Mono Below", 20.0f, 800.0f, 120.0f, Unit::hz, 0.0f, Section::tone, 3.0f),
    detail::ranged(ParamId::highCut, "highCut", "High Damp", 800.0f, 20000.0f, 9500.0f, Unit::hz, 0.0f, Section::tone,
                   3.0f),
    detail::ranged(ParamId::tilt, "tilt", "Tilt", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::tone, 12.0f),
    detail::ranged(ParamId::width, "width", "Width", 0.0f, 2.0f, 1.0f, Unit::percent, 1.0f, Section::tone, 1.0f),
    detail::amount(ParamId::shield, "shield", "Shield", 0.25f, Section::tone, 1.0f),
    detail::amount(ParamId::duck, "duck", "Duck", 0.0f, Section::output, 1.0f),
    detail::amount(ParamId::mix, "mix", "Mix", 0.38f, Section::output, 1.0f),
    detail::ranged(ParamId::outputGain, "outputGain", "Output", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, Section::output,
                   12.0f),

    // Bank 5: Motion, Chorus & Follower
    detail::amount(ParamId::motion, "motion", "Motion", 1.0f, Section::motion, 1.0f),
    detail::amount(ParamId::modDepth, "modDepth", "Chorus", 0.28f, Section::space, 1.0f),
    detail::ranged(ParamId::modRate, "modRate", "Chorus Rate", 0.05f, 6.0f, 0.55f, Unit::hz, 0.0f, Section::space,
                   3.0f),
    detail::ranged(ParamId::envSens, "envSens", "Sensitivity", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, Section::output,
                   12.0f),
    detail::speedSpec(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed"),
    detail::speedSpec(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed"),
    detail::speedSpec(ParamId::mod3Speed, "mod3Speed", "Mod 3 Speed"),
    detail::speedSpec(ParamId::mod4Speed, "mod4Speed", "Mod 4 Speed"),

    // Bank 6: Acoustic Architecture, Tempo Sync & Playable MIDI Door
    detail::choiceSpec(ParamId::geometry, "geometry", "Geometry", 0, choices::geometry, Section::space),
    detail::bipolar(ParamId::decayTilt, "decayTilt", "Decay Tilt", 0.0f, Section::space, 2.0f),
    detail::toggleSpec(ParamId::dvnSync, "dvnSync", "Window Sync", false, Section::envelope),
    detail::choiceSpec(ParamId::dvnBeats, "dvnBeats", "Window Beats", 4, choices::dvnBeats, Section::envelope),
    detail::toggleSpec(ParamId::preDelaySync, "preDelaySync", "Pre-Delay Sync", false, Section::envelope),
    detail::choiceSpec(ParamId::preDelayBeats, "preDelayBeats", "Pre-Delay Beats", 3, choices::preDelayBeats,
                       Section::envelope),
    detail::choiceSpec(ParamId::midiDoor, "midiDoor", "MIDI Door", 0, choices::midiDoor, Section::envelope),
    detail::amount(ParamId::shimmerSpread, "shimmerSpread", "Spread", 0.35f, Section::shimmer, 1.0f),

    // Setup (non-automatable, saved in presets and sessions except Mix Lock)
    detail::toggleSpec(ParamId::subLock, "subLock", "Sub Shield", true, Section::tone, false),
    detail::toggleSpec(ParamId::mixLock, "mixLock", "Mix Lock", false, Section::output, false),
    detail::choiceSpec(ParamId::envSource, "envSource", "Follower Source", 0, choices::envSource, Section::output,
                       false),
    detail::ranged(ParamId::envAttack, "envAttack", "Attack", 1.0f, 250.0f, 8.0f, Unit::ms, 0.0f, Section::output, 3.0f,
                   false),
    detail::ranged(ParamId::envRelease, "envRelease", "Release", 10.0f, 2000.0f, 160.0f, Unit::ms, 0.0f,
                   Section::output, 3.0f, false),
    detail::ranged(ParamId::inputGain, "inputGain", "Input", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, Section::output,
                   12.0f, false),
    detail::toggleSpec(ParamId::limit, "limit", "Limit", true, Section::output, false),
    detail::ranged(ParamId::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.5f, Unit::dB, 1.0f, Section::output, 6.0f,
                   false),
    ParamSpec{ParamId::glide,
              "glide",
              "Glide",
              ParamKind::continuous,
              0.0f,
              2000.0f,
              20.0f,
              Unit::ms,
              2.0f,
              {},
              false,
              ModScale::none,
              0.0f,
              ModTiming::block,
              Section::setup},

    AP_MOD_PARAMS(1, "1", "1"),
    AP_MOD_PARAMS(2, "2", "2"),
    AP_MOD_PARAMS(3, "3", "3"),
    AP_MOD_PARAMS(4, "4", "4"),
}};

#undef AP_MOD_PARAMS

constexpr const ParamSpec& spec(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }

static_assert(
    [] {
        int automatable = 0;
        for (std::size_t i = 0; i < kParams.size(); ++i) {
            if (static_cast<std::size_t>(kParams[i].id) != i)
                return false;
            if (kParams[i].automatable)
                ++automatable;
        }
        return automatable == kAutomatableCount;
    }(),
    "kParams must stay in ParamId order with exactly kAutomatableCount automatable parameters");

static_assert(kAutomatableCount <= 64, "Ableton Live shows a device panel up to 64 automatable parameters");

constexpr bool isModSpeed(ParamId id) noexcept {
    const int i = static_cast<int>(id);
    return i >= static_cast<int>(ParamId::mod1Speed) && i < static_cast<int>(ParamId::mod1Speed) + kModCount;
}

inline float clampValue(const ParamSpec& s, float value) noexcept AP_NONBLOCKING {
    return hba::core::clampParam(value, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}

inline float toNormalised(const ParamSpec& s, float real) noexcept AP_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

inline float fromNormalised(const ParamSpec& s, float norm) noexcept AP_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

struct Params {
    std::array<float, kParamCount> values{};

    constexpr float& operator[](ParamId id) noexcept AP_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept AP_NONBLOCKING {
        return values[static_cast<std::size_t>(id)];
    }
    constexpr bool on(ParamId id) const noexcept AP_NONBLOCKING { return (*this)[id] >= 0.5f; }
    constexpr bool flag(ParamId id) const noexcept AP_NONBLOCKING { return on(id); }
    void set(ParamId id, float v) noexcept AP_NONBLOCKING { (*this)[id] = clampValue(spec(id), v); }
    int choice(ParamId id) const noexcept AP_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), static_cast<int>(s.min), static_cast<int>(s.max));
    }

    static constexpr Params defaults() noexcept {
        Params p{};
        for (std::size_t i = 0; i < kParams.size(); ++i)
            p.values[i] = kParams[i].def;
        return p;
    }

    friend bool operator==(const Params&, const Params&) = default;
};

constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    const bool sign = s.min < 0.0f && s.max > 0.0f;
    const bool note = s.unit == Unit::hz && (s.id == ParamId::lowCut || s.id == ParamId::highCut);
    return {s.unit, sign, note};
}

std::optional<ParamId> findParam(std::string_view key);
std::string formatValue(const ParamSpec& s, float real);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace ap
