// SPDX-License-Identifier: AGPL-3.0-or-later
// Crestline's single parameter table: engine Params, JUCE host parameters, editor labels, presets,
// parameter reference JSON, and modulation destinations all derive from kParams.
//
// Host bank order (56 automatable parameters, seven banks of eight for Push / Ableton Live):
//   Bank 1 (0..7)  : macro1..macro8
//   Bank 2 (8..15) : Stage 1 Dispersive Chirp & Input (dispersion, chirpFocus, chirpSpread, subAnchor,
//                    chirpOrder, chirpPolarity, chirpOn, inputGain)
//   Bank 3 (16..23): Stage 2 3-Band OTT Global & Crossover (ottDepth, ottTime, ottTilt, lowXover,
//                    highXover, lowGain, midGain, highGain)
//   Bank 4 (24..31): Stage 2 3-Band OTT Thresholds & Ratios (lowDownThresh, midDownThresh, highDownThresh,
//                    ottDownRatio, lowUpThresh, midUpThresh, highUpThresh, ottUpRatio)
//   Bank 5 (32..39): Stage 3 24-Band Bark Perceptual Clipper (clipDrive, clipThresh, clipKnee, clipMasking,
//                    clipMode, clipMix, clipOn, clipPostTilt)
//   Bank 6 (40..47): Stage 4 Safety Peak Limiter & Output (ceiling, limRelease, limLink, limAutoRel,
//                    limitOn, mix, outputGain, autoGain)
//   Bank 7 (48..55): Motion, Follower & Band Times (motion, envSens, ottAttack, ottRelease, mod1..4Speed)
#pragma once

#include "cr/nonblocking.h"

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

namespace cr {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kPeerBusCount = 4;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t { macro, chirp, multiband, clip, limit, output, motion, setup };

enum class ParamId : std::uint8_t {
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    dispersion,
    chirpFocus,
    chirpSpread,
    subAnchor,
    chirpOrder,
    chirpPolarity,
    chirpOn,
    inputGain,

    ottDepth,
    ottTime,
    ottTilt,
    lowXover,
    highXover,
    lowGain,
    midGain,
    highGain,

    lowDownThresh,
    midDownThresh,
    highDownThresh,
    ottDownRatio,
    lowUpThresh,
    midUpThresh,
    highUpThresh,
    ottUpRatio,

    clipDrive,
    clipThresh,
    clipKnee,
    clipMasking,
    clipMode,
    clipMix,
    clipOn,
    clipPostTilt,

    ceiling,
    limRelease,
    limLink,
    limAutoRel,
    limitOn,
    mix,
    outputGain,
    autoGain,

    motion,
    envSens,
    ottAttack,
    ottRelease,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    latencyMode,
    oversample,
    mixLock,
    delta,
    envSource,
    envAttack,
    envRelease,
    peerBus,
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
inline constexpr int kAutomatableCount = 56;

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
    Section section = Section::chirp;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 4> chirpOrder{"4", "8", "12", "16"};
inline constexpr std::array<std::string_view, 2> chirpPolarity{"Down", "Split"};
inline constexpr std::array<std::string_view, 4> clipMode{"Perceptual", "Hard", "Soft", "Warm"};
inline constexpr std::array<std::string_view, 2> latencyMode{"Direct (0 smp)", "Precision (256 smp)"};
inline constexpr std::array<std::string_view, 3> oversample{"1x", "4x", "8x"};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};
inline constexpr std::array<std::string_view, 5> peerBus{"Off", "Peer 1", "Peer 2", "Peer 3", "Peer 4"};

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

enum class ChirpPolarity : std::uint8_t { down, split };
enum class ClipMode : std::uint8_t { perceptual, hard, soft, warm };
enum class LatencyMode : std::uint8_t { direct, precision };
enum class OversampleChoice : std::uint8_t { x1, x4, x8 };
enum class EnvSource : std::uint8_t { input, sidechain };
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

inline constexpr double kFollowerTimeConstants = 2.302585092994046;

namespace detail {
constexpr ParamSpec amount(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                           float reach = 0.0f) {
    return {
        .id = id, .key = key, .name = name, .def = def, .unit = Unit::percent, .modReach = reach, .section = section};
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

#define CR_MOD_PARAMS(N, K, L)                                                                                         \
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

    // Bank 2: Stage 1 Dispersive Allpass Chirp & Input
    detail::amount(ParamId::dispersion, "dispersion", "Dispersion", 0.0f, Section::chirp, 1.0f),
    detail::ranged(ParamId::chirpFocus, "chirpFocus", "Focus", 80.0f, 6000.0f, 650.0f, Unit::hz, 0.0f, Section::chirp,
                   3.0f),
    detail::amount(ParamId::chirpSpread, "chirpSpread", "Spread", 0.72f, Section::chirp, 1.0f),
    detail::ranged(ParamId::subAnchor, "subAnchor", "Sub Anchor", 20.0f, 250.0f, 90.0f, Unit::hz, 0.0f, Section::chirp,
                   2.5f),
    detail::choiceSpec(ParamId::chirpOrder, "chirpOrder", "Order", 1, choices::chirpOrder, Section::chirp),
    detail::choiceSpec(ParamId::chirpPolarity, "chirpPolarity", "Chirp Dir", 0, choices::chirpPolarity, Section::chirp),
    detail::toggleSpec(ParamId::chirpOn, "chirpOn", "Chirp", true, Section::chirp),
    detail::ranged(ParamId::inputGain, "inputGain", "Input", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, Section::output,
                   12.0f),

    // Bank 3: Stage 2 3-Band Upward-Downward OTT Global & Crossover
    detail::amount(ParamId::ottDepth, "ottDepth", "Depth", 0.0f, Section::multiband, 1.0f),
    detail::ranged(ParamId::ottTime, "ottTime", "Time", 0.10f, 4.00f, 1.00f, Unit::percent, 0.0f, Section::multiband,
                   2.0f),
    detail::ranged(ParamId::ottTilt, "ottTilt", "Tilt", -6.0f, 6.0f, 0.0f, Unit::dB, 1.0f, Section::multiband, 6.0f),
    detail::ranged(ParamId::lowXover, "lowXover", "Low Xover", 60.0f, 500.0f, 160.0f, Unit::hz, 0.0f,
                   Section::multiband, 2.0f),
    detail::ranged(ParamId::highXover, "highXover", "High Xover", 1000.0f, 10000.0f, 2600.0f, Unit::hz, 0.0f,
                   Section::multiband, 2.0f),
    detail::ranged(ParamId::lowGain, "lowGain", "Low Gain", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::multiband,
                   12.0f),
    detail::ranged(ParamId::midGain, "midGain", "Mid Gain", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::multiband,
                   12.0f),
    detail::ranged(ParamId::highGain, "highGain", "High Gain", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::multiband,
                   12.0f),

    // Bank 4: Stage 2 3-Band OTT Thresholds & Ratios
    detail::ranged(ParamId::lowDownThresh, "lowDownThresh", "Low Down", -48.0f, 0.0f, -18.0f, Unit::dB, 1.0f,
                   Section::multiband, 24.0f),
    detail::ranged(ParamId::midDownThresh, "midDownThresh", "Mid Down", -48.0f, 0.0f, -18.0f, Unit::dB, 1.0f,
                   Section::multiband, 24.0f),
    detail::ranged(ParamId::highDownThresh, "highDownThresh", "High Down", -48.0f, 0.0f, -18.0f, Unit::dB, 1.0f,
                   Section::multiband, 24.0f),
    detail::ranged(ParamId::ottDownRatio, "ottDownRatio", "Down Ratio", 1.0f, 20.0f, 4.0f, Unit::ratio, 0.0f,
                   Section::multiband, 2.0f),
    detail::ranged(ParamId::lowUpThresh, "lowUpThresh", "Low Up", -64.0f, -8.0f, -38.0f, Unit::dB, 1.0f,
                   Section::multiband, 24.0f),
    detail::ranged(ParamId::midUpThresh, "midUpThresh", "Mid Up", -64.0f, -8.0f, -38.0f, Unit::dB, 1.0f,
                   Section::multiband, 24.0f),
    detail::ranged(ParamId::highUpThresh, "highUpThresh", "High Up", -64.0f, -8.0f, -38.0f, Unit::dB, 1.0f,
                   Section::multiband, 24.0f),
    detail::ranged(ParamId::ottUpRatio, "ottUpRatio", "Up Ratio", 1.0f, 8.0f, 3.0f, Unit::ratio, 0.0f,
                   Section::multiband, 2.0f),

    // Bank 5: Stage 3 24-Band Bark Perceptual Masking Clipper
    detail::ranged(ParamId::clipDrive, "clipDrive", "Drive", 0.0f, 24.0f, 0.0f, Unit::dB, 1.0f, Section::clip, 12.0f),
    detail::ranged(ParamId::clipThresh, "clipThresh", "Threshold", -18.0f, 0.0f, -1.0f, Unit::dB, 1.0f, Section::clip,
                   12.0f),
    detail::amount(ParamId::clipKnee, "clipKnee", "Knee", 0.35f, Section::clip, 1.0f),
    detail::amount(ParamId::clipMasking, "clipMasking", "Masking", 0.85f, Section::clip, 1.0f),
    detail::choiceSpec(ParamId::clipMode, "clipMode", "Mode", 0, choices::clipMode, Section::clip),
    detail::amount(ParamId::clipMix, "clipMix", "Clip Mix", 1.0f, Section::clip, 1.0f),
    detail::toggleSpec(ParamId::clipOn, "clipOn", "Clipper", true, Section::clip),
    detail::ranged(ParamId::clipPostTilt, "clipPostTilt", "Clip Tone", -6.0f, 6.0f, 0.0f, Unit::dB, 1.0f, Section::clip,
                   6.0f),

    // Bank 6: Stage 4 Safety Peak Limiter & Output
    detail::ranged(ParamId::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, Unit::dB, 1.0f, Section::limit, 6.0f),
    detail::ranged(ParamId::limRelease, "limRelease", "Release", 10.0f, 500.0f, 65.0f, Unit::ms, 0.0f, Section::limit,
                   3.0f),
    detail::amount(ParamId::limLink, "limLink", "Link", 1.0f, Section::limit, 1.0f),
    detail::toggleSpec(ParamId::limAutoRel, "limAutoRel", "Auto Rel", true, Section::limit),
    detail::toggleSpec(ParamId::limitOn, "limitOn", "Limiter", true, Section::limit),
    detail::amount(ParamId::mix, "mix", "Mix", 1.0f, Section::output, 1.0f),
    detail::ranged(ParamId::outputGain, "outputGain", "Output", -24.0f, 12.0f, 0.0f, Unit::dB, 1.0f, Section::output,
                   12.0f),
    detail::toggleSpec(ParamId::autoGain, "autoGain", "Auto-Gain", false, Section::output),

    // Bank 7: Motion, Follower & Band Envelope Times
    detail::amount(ParamId::motion, "motion", "Motion", 1.0f, Section::motion, 1.0f),
    detail::ranged(ParamId::envSens, "envSens", "Sensitivity", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, Section::output,
                   12.0f),
    detail::ranged(ParamId::ottAttack, "ottAttack", "Attack", 0.5f, 60.0f, 8.0f, Unit::ms, 0.0f, Section::multiband,
                   3.0f),
    detail::ranged(ParamId::ottRelease, "ottRelease", "Release", 15.0f, 500.0f, 120.0f, Unit::ms, 0.0f,
                   Section::multiband, 3.0f),
    detail::speedSpec(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed"),
    detail::speedSpec(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed"),
    detail::speedSpec(ParamId::mod3Speed, "mod3Speed", "Mod 3 Speed"),
    detail::speedSpec(ParamId::mod4Speed, "mod4Speed", "Mod 4 Speed"),

    // Setup (non-automatable; mixLock & delta are session-only and skipped by presetCarries)
    detail::choiceSpec(ParamId::latencyMode, "latencyMode", "Latency", 1, choices::latencyMode, Section::limit, false),
    detail::choiceSpec(ParamId::oversample, "oversample", "Oversample", 2, choices::oversample, Section::limit, false),
    detail::toggleSpec(ParamId::mixLock, "mixLock", "Lock Mix", false, Section::output, false),
    detail::toggleSpec(ParamId::delta, "delta", "Delta", false, Section::output, false),
    detail::choiceSpec(ParamId::envSource, "envSource", "Follower Source", 0, choices::envSource, Section::output,
                       false),
    detail::ranged(ParamId::envAttack, "envAttack", "Env Attack", 1.0f, 120.0f, 5.0f, Unit::ms, 0.0f, Section::output,
                   3.0f, false),
    detail::ranged(ParamId::envRelease, "envRelease", "Env Release", 15.0f, 800.0f, 140.0f, Unit::ms, 0.0f,
                   Section::output, 3.0f, false),
    detail::choiceSpec(ParamId::peerBus, "peerBus", "Peer Bus", 0, choices::peerBus, Section::output, false),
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

    CR_MOD_PARAMS(1, "1", "1"),
    CR_MOD_PARAMS(2, "2", "2"),
    CR_MOD_PARAMS(3, "3", "3"),
    CR_MOD_PARAMS(4, "4", "4"),
}};

#undef CR_MOD_PARAMS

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

inline float clampValue(const ParamSpec& s, float value) noexcept CR_NONBLOCKING {
    return hba::core::clampParam(value, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}

inline float toNormalised(const ParamSpec& s, float real) noexcept CR_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

inline float fromNormalised(const ParamSpec& s, float norm) noexcept CR_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

struct Params {
    std::array<float, kParamCount> values{};

    constexpr float& operator[](ParamId id) noexcept CR_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept CR_NONBLOCKING {
        return values[static_cast<std::size_t>(id)];
    }
    constexpr bool on(ParamId id) const noexcept CR_NONBLOCKING { return (*this)[id] >= 0.5f; }
    constexpr bool flag(ParamId id) const noexcept CR_NONBLOCKING { return on(id); }
    void set(ParamId id, float v) noexcept CR_NONBLOCKING { (*this)[id] = clampValue(spec(id), v); }
    int choice(ParamId id) const noexcept CR_NONBLOCKING {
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
    const bool note = s.unit == Unit::hz && (s.id == ParamId::chirpFocus || s.id == ParamId::subAnchor ||
                                             s.id == ParamId::lowXover || s.id == ParamId::highXover);
    return {s.unit, sign, note};
}

std::optional<ParamId> findParam(std::string_view key);
std::string formatValue(const ParamSpec& s, float real);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace cr
