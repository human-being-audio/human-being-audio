// SPDX-License-Identifier: AGPL-3.0-or-later
// Coriolis's single parameter table: engine Params, JUCE host parameters, editor labels, presets,
// parameter reference JSON, and modulation destinations all derive from kParams.
//
// Host bank order (56 automatable parameters, seven banks of eight for Push / Ableton Live):
//   Bank 1 (0..7)  : macro1..macro8
//   Bank 2 (8..15) : Morph Field & Cross-Feedback Topology (morph, swirl, topology, fbBtoA, fbDtoC,
//                    fbSpiral, envToMorph, freeze)
//   Bank 3 (16..23): Node A (engine, rate, depth, spread, feedback, level) + Node B (engine, rate)
//   Bank 4 (24..31): Node B (depth, spread, feedback, level) + Node C (engine, rate, depth, spread)
//   Bank 5 (32..39): Node C (feedback, level) + Node D (engine, rate, depth, spread, feedback, level)
//   Bank 6 (40..47): Tone & Space Guardrails (subShieldHz, filterModel, filterCutoff, filterRes,
//                    tilt, width, drive, duck)
//   Bank 7 (48..55): Output, Follower & Motion Speeds (mix, outputGain, motion, envSens, mod1..4Speed)
#pragma once

#include "co/nonblocking.h"

#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/filter.h>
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

namespace co {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kNodeCount = 4;
inline constexpr int kNodeParamStride = 6;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

enum class Section : std::uint8_t { macro, field, nodeA, nodeB, nodeC, nodeD, tone, output, motion, setup };

enum class NodeEngine : std::uint8_t {
    phaserDdl,
    doppler,
    vanDerPol,
    cavity,
    octaChorus,
    vortex,
    microPitch,
    nonLinHalo,
    count
};
inline constexpr int kNodeEngineCount = static_cast<int>(NodeEngine::count);

enum class Topology : std::uint8_t { serial, dual, quad, cross, count };
inline constexpr int kTopologyCount = static_cast<int>(Topology::count);

enum class NodeField : std::uint8_t { engine, rate, depth, spread, feedback, level };

enum class EnvSource : std::uint8_t { input, sidechain };
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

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
    swirl,
    topology,
    fbBtoA,
    fbDtoC,
    fbSpiral,
    envToMorph,
    freeze,

    nodeAEngine,
    nodeARate,
    nodeADepth,
    nodeASpread,
    nodeAFeedback,
    nodeALevel,

    nodeBEngine,
    nodeBRate,
    nodeBDepth,
    nodeBSpread,
    nodeBFeedback,
    nodeBLevel,

    nodeCEngine,
    nodeCRate,
    nodeCDepth,
    nodeCSpread,
    nodeCFeedback,
    nodeCLevel,

    nodeDEngine,
    nodeDRate,
    nodeDDepth,
    nodeDSpread,
    nodeDFeedback,
    nodeDLevel,

    subShieldHz,
    filterModel,
    filterCutoff,
    filterRes,
    tilt,
    width,
    drive,
    duck,

    mix,
    outputGain,
    motion,
    envSens,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    // Setup (non-automatable, persisted in presets & sessions except Mix Lock)
    springMode,
    springTime,
    tempoSync,
    subLock,
    mixLock,
    filterShape,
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

constexpr ParamId nodeParam(int node, NodeField field) noexcept {
    const int n = std::clamp(node, 0, kNodeCount - 1);
    return static_cast<ParamId>(static_cast<int>(ParamId::nodeAEngine) + n * kNodeParamStride +
                                static_cast<int>(field));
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
    Section section = Section::field;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 2> latchSpring{"Latch", "Spring"};
inline constexpr std::array<std::string_view, kTopologyCount> topology{"Serial", "Dual", "Quad", "Cross"};
inline constexpr std::array<std::string_view, kNodeEngineCount> nodeEngine{
    "Phaser-DDL", "Doppler", "Van der Pol", "Cavity", "Octa-Chorus", "Vortex", "Micro-Pitch", "Non-Lin Halo",
};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};

constexpr std::array<std::string_view, hba::dsp::kFilterModelCount> makeFilterLabels() noexcept {
    std::array<std::string_view, hba::dsp::kFilterModelCount> out{};
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = hba::dsp::kFilterInfo[i].name;
    return out;
}
inline constexpr auto filterModel = makeFilterLabels();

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

// Time to travel 90% of a step: ln(10) one-pole time constants.
inline constexpr double kFollowerTimeConstants = 2.302585092994046;

namespace detail {
constexpr ParamSpec amount(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                           float reach = 1.0f, bool automatable = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .def = def,
            .unit = Unit::percent,
            .automatable = automatable,
            .modReach = reach,
            .section = section};
}
constexpr ParamSpec bipolar(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                            float reach = 2.0f, bool automatable = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = -1.0f,
            .def = def,
            .unit = Unit::percent,
            .automatable = automatable,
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
                               bool automatable = true, std::span<const std::string_view> labels = choices::offOn) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = labels,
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
            .min = 0.25f,
            .max = 4.0f,
            .def = 1.0f,
            .unit = Unit::ratio,
            .skew = 0.0f,
            .modReach = 2.0f,
            .section = Section::motion};
}
constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}
} // namespace detail

#define CO_NODE_PARAMS(L, K, SEC, ENG, RATE, DEPTH, SPREAD, FB, LVL)                                                   \
    detail::mutates(0.28f, detail::choiceSpec(ParamId::node##L##Engine, "node" K "Engine", "Node " K " Engine", ENG,   \
                                              choices::nodeEngine, SEC)),                                              \
        detail::mutates(0.38f,                                                                                         \
                        detail::amount(ParamId::node##L##Rate, "node" K "Rate", "Node " K " Rate", RATE, SEC, 1.0f)),  \
        detail::mutates(                                                                                               \
            0.34f, detail::amount(ParamId::node##L##Depth, "node" K "Depth", "Node " K " Depth", DEPTH, SEC, 1.0f)),   \
        detail::mutates(0.36f, detail::amount(ParamId::node##L##Spread, "node" K "Spread", "Node " K " Spread",        \
                                              SPREAD, SEC, 1.0f)),                                                     \
        detail::mutates(0.30f, detail::bipolar(ParamId::node##L##Feedback, "node" K "Feedback", "Node " K " Feedback", \
                                               FB, SEC, 2.0f)),                                                        \
        detail::mutates(0.24f,                                                                                         \
                        detail::amount(ParamId::node##L##Level, "node" K "Level", "Node " K " Level", LVL, SEC, 1.0f))

#define CO_MOD_PARAMS(N, K, L)                                                                                         \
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
            static_cast<float>(hba::dsp::kLaneSwingMin), Unit::percent, 1.0f, {}, false, ModScale::linear,             \
            static_cast<float>(hba::dsp::kLaneSwingMax - hba::dsp::kLaneSwingMin), ModTiming::block, Section::motion   \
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

    // Bank 2: Morph Field & Cross-Feedback Topology
    detail::mutates(0.38f, detail::amount(ParamId::morph, "morph", "Morph", 0.25f, Section::field, 1.0f)),
    detail::mutates(0.40f, detail::amount(ParamId::swirl, "swirl", "Swirl", 0.30f, Section::field, 1.0f)),
    detail::mutates(
        0.35f, detail::choiceSpec(ParamId::topology, "topology", "Topology", 1, choices::topology, Section::field)),
    detail::mutates(0.28f, detail::bipolar(ParamId::fbBtoA, "fbBtoA", "B to A", 0.0f, Section::field, 2.0f)),
    detail::mutates(0.28f, detail::bipolar(ParamId::fbDtoC, "fbDtoC", "D to C", 0.0f, Section::field, 2.0f)),
    detail::mutates(0.28f, detail::bipolar(ParamId::fbSpiral, "fbSpiral", "Spiral", 0.0f, Section::field, 2.0f)),
    detail::mutates(0.24f,
                    detail::bipolar(ParamId::envToMorph, "envToMorph", "Env to Morph", 0.0f, Section::field, 2.0f)),
    detail::toggleSpec(ParamId::freeze, "freeze", "Freeze", false, Section::field),

    // Banks 3..5: Nodes A, B, C, D (Clean parallel Dual rack: Octa-Chorus || Non-Lin Halo; B & C muted until needed)
    CO_NODE_PARAMS(A, "A", Section::nodeA, 4, 0.26f, 0.56f, 0.80f, 0.0f, 0.90f),
    CO_NODE_PARAMS(B, "B", Section::nodeB, 0, 0.28f, 0.55f, 0.65f, -0.42f, 0.0f),
    CO_NODE_PARAMS(C, "C", Section::nodeC, 5, 0.48f, 0.35f, 0.45f, 0.35f, 0.0f),
    CO_NODE_PARAMS(D, "D", Section::nodeD, 7, 0.46f, 0.56f, 0.78f, 0.12f, 0.65f),

    // Bank 6: Tone & Space Guardrails
    detail::ranged(ParamId::subShieldHz, "subShieldHz", "Mono Below", 20.0f, 300.0f, 110.0f, Unit::hz, 0.0f,
                   Section::tone, 3.0f),
    detail::choiceSpec(ParamId::filterModel, "filterModel", "Filter", static_cast<int>(hba::dsp::FilterModel::thru),
                       choices::filterModel, Section::tone),
    detail::mutates(0.26f, detail::ranged(ParamId::filterCutoff, "filterCutoff", "Cutoff", 20.0f, 20000.0f, 12000.0f,
                                          Unit::hz, 0.0f, Section::tone, 4.0f)),
    detail::mutates(0.22f, detail::amount(ParamId::filterRes, "filterRes", "Resonance", 0.15f, Section::tone, 1.0f)),
    detail::mutates(0.20f, detail::ranged(ParamId::tilt, "tilt", "Tilt", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f,
                                          Section::tone, 12.0f)),
    detail::mutates(0.20f, detail::ranged(ParamId::width, "width", "Width", 0.0f, 2.0f, 1.15f, Unit::percent, 1.0f,
                                          Section::tone, 1.0f)),
    detail::mutates(0.24f, detail::amount(ParamId::drive, "drive", "Bus Drive", 0.0f, Section::tone, 1.0f)),
    detail::amount(ParamId::duck, "duck", "Duck", 0.0f, Section::output, 1.0f),

    // Bank 7: Output, Follower & Motion Speeds
    detail::amount(ParamId::mix, "mix", "Mix", 0.46f, Section::output, 1.0f),
    detail::ranged(ParamId::outputGain, "outputGain", "Output", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, Section::output,
                   12.0f),
    detail::amount(ParamId::motion, "motion", "Motion", 1.0f, Section::motion, 1.0f),
    detail::ranged(ParamId::envSens, "envSens", "Sensitivity", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, Section::output,
                   12.0f),
    detail::speedSpec(ParamId::mod1Speed, "mod1Speed", "Mod 1 Speed"),
    detail::speedSpec(ParamId::mod2Speed, "mod2Speed", "Mod 2 Speed"),
    detail::speedSpec(ParamId::mod3Speed, "mod3Speed", "Mod 3 Speed"),
    detail::speedSpec(ParamId::mod4Speed, "mod4Speed", "Mod 4 Speed"),

    // Setup (non-automatable)
    detail::toggleSpec(ParamId::springMode, "springMode", "Orb Return", false, Section::field, false,
                       choices::latchSpring),
    ParamSpec{ParamId::springTime,
              "springTime",
              "Spring Time",
              ParamKind::continuous,
              60.0f,
              1200.0f,
              240.0f,
              Unit::ms,
              0.0f,
              {},
              false,
              ModScale::none,
              0.0f,
              ModTiming::block,
              Section::field},
    detail::toggleSpec(ParamId::tempoSync, "tempoSync", "Tempo Sync", true, Section::field, false),
    detail::toggleSpec(ParamId::subLock, "subLock", "Sub Shield", true, Section::tone, false),
    detail::toggleSpec(ParamId::mixLock, "mixLock", "Mix Lock", false, Section::output, false),
    detail::amount(ParamId::filterShape, "filterShape", "Filter Shape", 0.5f, Section::tone, 1.0f, false),
    detail::choiceSpec(ParamId::envSource, "envSource", "Follower Source", 0, choices::envSource, Section::output,
                       false),
    detail::ranged(ParamId::envAttack, "envAttack", "Attack", 1.0f, 250.0f, 6.0f, Unit::ms, 0.0f, Section::output, 3.0f,
                   false),
    detail::ranged(ParamId::envRelease, "envRelease", "Release", 10.0f, 2000.0f, 140.0f, Unit::ms, 0.0f,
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
              18.0f,
              Unit::ms,
              2.0f,
              {},
              false,
              ModScale::none,
              0.0f,
              ModTiming::block,
              Section::setup},

    CO_MOD_PARAMS(1, "1", "1"),
    CO_MOD_PARAMS(2, "2", "2"),
    CO_MOD_PARAMS(3, "3", "3"),
    CO_MOD_PARAMS(4, "4", "4"),
}};

#undef CO_NODE_PARAMS
#undef CO_MOD_PARAMS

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

inline float clampValue(const ParamSpec& s, float value) noexcept CO_NONBLOCKING {
    return hba::core::clampParam(value, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}

inline float toNormalised(const ParamSpec& s, float real) noexcept CO_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

inline float fromNormalised(const ParamSpec& s, float norm) noexcept CO_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

struct Params {
    std::array<float, kParamCount> values{};

    constexpr float& operator[](ParamId id) noexcept CO_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept CO_NONBLOCKING {
        return values[static_cast<std::size_t>(id)];
    }
    constexpr bool on(ParamId id) const noexcept CO_NONBLOCKING { return (*this)[id] >= 0.5f; }
    constexpr bool flag(ParamId id) const noexcept CO_NONBLOCKING { return on(id); }
    void set(ParamId id, float v) noexcept CO_NONBLOCKING { (*this)[id] = clampValue(spec(id), v); }
    int choice(ParamId id) const noexcept CO_NONBLOCKING {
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
    const bool note = s.unit == Unit::hz && (s.id == ParamId::subShieldHz || s.id == ParamId::filterCutoff);
    return {s.unit, sign, note};
}

std::optional<ParamId> findParam(std::string_view key);
std::string formatValue(const ParamSpec& s, float real);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace co
