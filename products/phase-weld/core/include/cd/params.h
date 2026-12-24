// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Phase Weld parameter contract: the featured Push/Live banks, the session controls and the six Studio Kit modulators.
#pragma once

#include <hba/core/automation.h>

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/dsp/bark_bands.h>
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

namespace cd {

using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

enum class TriggerSource : std::uint8_t { sidechain = 0, self = 1, peer1 = 2, peer2 = 3, peer3 = 4, peer4 = 5 };
enum class PartMode : std::uint8_t { centerOut = 0, keyPan = 1, midOnly = 2, sideOnly = 3 };
enum class PeerRole : std::uint8_t { bass = 0, pad = 1, synth = 2, lead = 3, vocal = 4, drums = 5, kick = 6, bus = 7 };
enum class PeerSendBus : std::uint8_t { off = 0, peer1 = 1, peer2 = 2, peer3 = 3, peer4 = 4 };
enum class FilterMode : std::uint8_t { lowpass = 0, bandpass = 1, highpass = 2, notch = 3 };
enum class QualityMode : std::uint8_t { fast1x = 0, studio2x = 1, ultra4x = 2 };
enum class AuditionScene : std::uint8_t { off = 0, kickSub = 1, vocalPad = 2, snareSynth = 3, breakReese = 4 };

inline constexpr std::array<std::string_view, 2> kToggleChoices{"Off", "On"};
inline constexpr std::array<std::string_view, 2> kPolarityChoices{"Normal", "Invert"};
inline constexpr std::array<std::string_view, 6> kTriggerSourceChoices{"Sidechain", "Self",   "Peer 1",
                                                                       "Peer 2",    "Peer 3", "Peer 4"};
inline constexpr std::array<std::string_view, 4> kPartModeChoices{"Center Out", "Key Pan", "Mid Only", "Side Only"};
inline constexpr std::array<std::string_view, 8> kPeerRoleChoices{"Bass",  "Pad",   "Synth", "Lead",
                                                                  "Vocal", "Drums", "Kick",  "Bus"};
inline constexpr std::array<std::string_view, 5> kPeerSendBusChoices{"Off", "Peer 1", "Peer 2", "Peer 3", "Peer 4"};
inline constexpr std::array<std::string_view, 4> kFilterModeChoices{"Lowpass", "Bandpass", "Highpass", "Notch"};
inline constexpr std::array<std::string_view, 3> kQualityChoices{"1x Fast", "2x Studio", "4x Ultra"};
inline constexpr std::array<std::string_view, 5> kAuditionSceneChoices{"Off", "Kick + Sub", "Vocal + Pad",
                                                                       "Snare + Synth", "Break + Reese"};

inline constexpr std::array<std::string_view, 5> kModModeChoices{"Sync", "Retrig", "1-Shot", "Free", "Free R"};
inline constexpr auto kModRateChoices = hba::dsp::kLaneLengthLabels;
inline constexpr auto kModRateQuarters = hba::dsp::kLaneLengthQuarters;
inline constexpr auto kModFeelChoices = hba::dsp::kLaneFeelLabels;
inline constexpr auto kModRatioChoices = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 7> kModFollowChoices{"Own",   "Mod 1", "Mod 2", "Mod 3",
                                                                   "Mod 4", "Mod 5", "Mod 6"};
inline constexpr std::array<std::string_view, 9> kModShapeChoices{"Sine",  "Triangle", "Ramp Up", "Ramp Down", "Square",
                                                                  "Steps", "Custom",   "Drift",   "ADSR"};

enum class ParamId : std::uint16_t {
    macro1 = 0,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    force,
    parting,
    partWidth,
    sensitivity,
    attackMs,
    releaseMs,
    spread,
    mix,

    focusLowHz,
    focusHighHz,
    keyTilt,
    triggerSource,
    partMode,
    magnetHarm,
    magnetGlue,
    deltaListen,

    subLock,
    subFreq,
    subPhaseDeg,
    subPolarity,
    subDuck,
    subDuckRelMs,
    subShield,
    subGain,

    stnFocus,
    sineWeight,
    transWeight,
    noiseWeight,
    transPunch,
    bodyGlue,
    drive,
    driveTone,

    perfX,
    perfY,
    peerRole,
    peerSendBus,
    duckFloorDb,
    attractCeilDb,
    stereoLink,
    motion,

    filterMode,
    filterHz,
    filterRes,
    toneTilt,
    width,
    limit,
    ceiling,
    outputGain,

    partFreqHz,
    partSlope,
    phaseSpeed,
    phaseConf,
    sineGain,
    transGain,
    noiseGain,
    autoGain,

    // session / audition / quality controls
    quality,
    auditionScene,
    monitorTrigger,

    // The six unified Studio Kit modulators, non-featured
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
using hba::dsp::kBarkCount;
inline constexpr int kPeerBusCount = 4;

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

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Unit : std::uint8_t { none, percent, ms, degrees, dB, hz, semitones, speed };
// How a route moves a parameter: the shared matrix's scales (hba/core/modulation.h).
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
    bool featured = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
    bool automatable = true;
};

namespace detail {
constexpr ParamSpec cont(std::string_view key, std::string_view name, float min, float max, float def, float skew,
                         Unit unit, bool featured = true, ModScale mod = ModScale::automatic, float modReach = 0.0f) {
    return {key, name, ParamKind::continuous, min, max, def, skew, unit, {}, featured, mod, modReach};
}

constexpr ParamSpec tog(std::string_view key, std::string_view name, bool def, bool featured = true) {
    return {key,  name,       ParamKind::toggle, 0.0f,     1.0f,           def ? 1.0f : 0.0f,
            1.0f, Unit::none, kToggleChoices,    featured, ModScale::none, 0.0f};
}

template <std::size_t N>
constexpr ParamSpec pick(std::string_view key, std::string_view name, const std::array<std::string_view, N>& choices,
                         int def, bool featured = true) {
    return {key,
            name,
            ParamKind::choice,
            0.0f,
            static_cast<float>(N - 1),
            static_cast<float>(def),
            1.0f,
            Unit::none,
            choices,
            featured,
            ModScale::none,
            0.0f};
}

constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}
} // namespace detail

namespace detail {
inline constexpr hba::core::LaneDesign kLaneDesign{.hzFloor = hba::dsp::kLaneFloorHz};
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

    detail::mutates(
        0.35f, detail::cont("force", "Force", -1.0f, 1.0f, -0.45f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f)),
    detail::mutates(0.35f, detail::cont("parting", "Parting", 0.0f, 1.0f, 0.55f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.32f, detail::cont("partWidth", "Part Width", 0.0f, 2.0f, 1.25f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::cont("sensitivity", "Sensitivity", -36.0f, 24.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 18.0f),
    detail::mutates(
        0.30f, detail::cont("attackMs", "Attack", 0.5f, 80.0f, 4.0f, 0.0f, Unit::ms, true, ModScale::octaves, 3.0f)),
    detail::mutates(0.30f, detail::cont("releaseMs", "Release", 15.0f, 600.0f, 110.0f, 0.0f, Unit::ms, true,
                                        ModScale::octaves, 3.0f)),
    detail::mutates(
        0.35f, detail::cont("spread", "Spread", 0.0f, 1.0f, 0.35f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f)),
    detail::cont("mix", "Mix", 0.0f, 1.0f, 1.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),

    detail::mutates(0.30f, detail::cont("focusLowHz", "Focus Low", 20.0f, 2000.0f, 110.0f, 0.0f, Unit::hz, true,
                                        ModScale::octaves, 3.0f)),
    detail::mutates(0.30f, detail::cont("focusHighHz", "Focus High", 400.0f, 20000.0f, 14000.0f, 0.0f, Unit::hz, true,
                                        ModScale::octaves, 3.0f)),
    detail::mutates(
        0.30f, detail::cont("keyTilt", "Key Tilt", -6.0f, 6.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 6.0f)),
    detail::pick("triggerSource", "Trigger", kTriggerSourceChoices, 0, true),
    detail::mutates(0.25f, detail::pick("partMode", "Part Mode", kPartModeChoices, 0, true)),
    detail::mutates(0.35f, detail::cont("magnetHarm", "Magnet Harm", 0.0f, 1.0f, 0.35f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.32f, detail::cont("magnetGlue", "Magnet Glue", 0.0f, 1.0f, 0.25f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::tog("deltaListen", "Delta", false, true),

    detail::mutates(0.28f, detail::cont("subLock", "Sub Lock", 0.0f, 1.0f, 0.65f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.25f, detail::cont("subFreq", "Sub Split", 40.0f, 200.0f, 105.0f, 0.0f, Unit::hz, true,
                                        ModScale::octaves, 1.5f)),
    detail::mutates(0.30f, detail::cont("subPhaseDeg", "Phase Trim", -180.0f, 180.0f, 0.0f, 1.0f, Unit::degrees, true,
                                        ModScale::linear, 180.0f)),
    detail::pick("subPolarity", "Sub Polarity", kPolarityChoices, 0, true),
    detail::mutates(0.30f, detail::cont("subDuck", "Sub Duck", 0.0f, 1.0f, 0.20f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.28f, detail::cont("subDuckRelMs", "Sub Release", 15.0f, 400.0f, 90.0f, 0.0f, Unit::ms, true,
                                        ModScale::octaves, 2.5f)),
    detail::tog("subShield", "Mono Sub", true, true),
    detail::cont("subGain", "Sub Gain", -12.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f),

    detail::mutates(0.35f, detail::cont("stnFocus", "STN Focus", 0.0f, 1.0f, 0.58f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.30f, detail::cont("sineWeight", "Sines Weight", 0.0f, 1.0f, 1.0f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.30f, detail::cont("transWeight", "Trans Weight", 0.0f, 1.0f, 0.25f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.30f, detail::cont("noiseWeight", "Noise Weight", 0.0f, 1.0f, 0.85f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.32f, detail::cont("transPunch", "Trans Punch", -1.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.32f, detail::cont("bodyGlue", "Body Glue", 0.0f, 1.0f, 0.15f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(
        0.28f, detail::cont("drive", "Drive", 0.0f, 1.0f, 0.15f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f)),
    detail::mutates(0.35f, detail::cont("driveTone", "Drive Tone", 0.0f, 1.0f, 0.50f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),

    detail::cont("perfX", "Field X", -1.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::cont("perfY", "Field Y", -1.0f, 1.0f, 0.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),
    detail::pick("peerRole", "Track Role", kPeerRoleChoices, 0, true),
    detail::pick("peerSendBus", "Send Bus", kPeerSendBusChoices, 0, true),
    detail::mutates(0.25f, detail::cont("duckFloorDb", "Carve Floor", -36.0f, 0.0f, -18.0f, 1.0f, Unit::dB, true,
                                        ModScale::linear, 18.0f)),
    detail::mutates(0.25f, detail::cont("attractCeilDb", "Magnet Ceil", 0.0f, 12.0f, 6.0f, 1.0f, Unit::dB, true,
                                        ModScale::linear, 6.0f)),
    detail::mutates(0.25f, detail::cont("stereoLink", "Stereo Link", 0.0f, 1.0f, 0.75f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(
        0.25f, detail::cont("motion", "Motion", 0.0f, 1.0f, 1.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f)),

    detail::mutates(0.25f, detail::pick("filterMode", "Filter Mode", kFilterModeChoices, 0, true)),
    detail::mutates(0.35f, detail::cont("filterHz", "Filter", 25.0f, 20000.0f, 18000.0f, 0.0f, Unit::hz, true,
                                        ModScale::octaves, 5.0f)),
    detail::mutates(0.30f, detail::cont("filterRes", "Resonance", 0.0f, 0.90f, 0.08f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 0.90f)),
    detail::mutates(
        0.30f, detail::cont("toneTilt", "Tilt", -12.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f)),
    detail::mutates(
        0.25f, detail::cont("width", "Width", 0.0f, 2.0f, 1.0f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f)),
    detail::tog("limit", "Limit", true, true),
    detail::cont("ceiling", "Ceiling", -6.0f, 0.0f, -0.3f, 1.0f, Unit::dB, true, ModScale::none),
    detail::cont("outputGain", "Output", -24.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true, ModScale::linear, 12.0f),

    detail::mutates(0.30f, detail::cont("partFreqHz", "Part Floor", 120.0f, 4000.0f, 240.0f, 0.0f, Unit::hz, true,
                                        ModScale::octaves, 2.5f)),
    detail::mutates(0.32f, detail::cont("partSlope", "Part Slope", 0.0f, 1.0f, 0.50f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.30f, detail::cont("phaseSpeed", "Servo Speed", 10.0f, 250.0f, 45.0f, 0.0f, Unit::ms, true,
                                        ModScale::octaves, 2.0f)),
    detail::mutates(0.30f, detail::cont("phaseConf", "Coherence", 0.0f, 1.0f, 0.35f, 1.0f, Unit::percent, true,
                                        ModScale::linear, 1.0f)),
    detail::mutates(0.22f, detail::cont("sineGain", "Sines Trim", -12.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true,
                                        ModScale::linear, 12.0f)),
    detail::mutates(0.22f, detail::cont("transGain", "Trans Trim", -12.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true,
                                        ModScale::linear, 12.0f)),
    detail::mutates(0.22f, detail::cont("noiseGain", "Noise Trim", -12.0f, 12.0f, 0.0f, 1.0f, Unit::dB, true,
                                        ModScale::linear, 12.0f)),
    detail::cont("autoGain", "Auto Makeup", 0.0f, 1.0f, 0.40f, 1.0f, Unit::percent, true, ModScale::linear, 1.0f),

    // session / audition / quality controls
    detail::pick("quality", "Quality", kQualityChoices, 1, false),
    detail::pick("auditionScene", "Audition", kAuditionSceneChoices, 0, false),
    detail::tog("monitorTrigger", "Monitor Key", false, false),
};
} // namespace detail

inline constexpr auto kParams = hba::core::hostTable(
    hba::core::joinRows(std::to_array(detail::kFixedRows),
                        // The six unified Studio Kit modulators
                        detail::lane(0, {.on = 1.0f, .rate = 5, .depth = 0.35f, .hz = 1.0f}),
                        detail::lane(1, {.on = 1.0f, .rate = 6, .depth = 0.28f, .shape = 1, .hz = 2.0f}),
                        detail::lane(2, {.rate = 7, .depth = 0.40f, .shape = 2, .hz = 0.5f}),
                        detail::lane(3, {.rate = 4, .depth = 0.35f, .shape = 7, .hz = 0.35f}),
                        detail::lane(4, {.rate = 8, .depth = 0.45f, .shape = 4, .hz = 4.0f}),
                        detail::lane(5, {.rate = 5, .depth = 0.50f, .shape = 8, .hz = 1.5f})),
    {"quality", "auditionScene", "monitorTrigger"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);

constexpr const ParamSpec& spec(ParamId id) {
    return kParams[std::min(static_cast<std::size_t>(id), kParams.size() - 1)];
}

constexpr int countFeatured() {
    int n = 0;
    for (const auto& s : kParams)
        n += s.featured ? 1 : 0;
    return n;
}
static_assert(countFeatured() == 64, "Phase Weld exposes exactly 64 featured parameters (8 Push/Live banks)");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7);

constexpr bool startsAt(ParamId first, std::string_view key, int index) {
    return static_cast<int>(first) == index && kParams[static_cast<std::size_t>(first)].key == key;
}
static_assert(startsAt(ParamId::macro1, "macro1", 0) && startsAt(ParamId::force, "force", 8) &&
                  startsAt(ParamId::focusLowHz, "focusLowHz", 16) && startsAt(ParamId::subLock, "subLock", 24) &&
                  startsAt(ParamId::stnFocus, "stnFocus", 32) && startsAt(ParamId::perfX, "perfX", 40) &&
                  startsAt(ParamId::filterMode, "filterMode", 48) && startsAt(ParamId::partFreqHz, "partFreqHz", 56) &&
                  startsAt(ParamId::quality, "quality", 64) && startsAt(ParamId::mod1On, "mod1On", 67),
              "A Push/Live bank holds eight parameters: the enum and kParams must both start bank n at 8 * (n - 1), "
              "and the non-featured session controls (three) and then the modulators follow the 64 featured ones");
static_assert(static_cast<int>(ParamId::mod1On) + kModCount * kModStride == static_cast<int>(ParamId::count),
              "The six modulators end the table: kModStride fields each, contiguous after the session controls");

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

    bool on(ParamId id) const noexcept { return (*this)[id] >= 0.5f; }
    int choice(ParamId id) const noexcept {
        const auto& s = spec(id);
        const int maxIdx = std::max(0, static_cast<int>(s.choices.size()) - 1);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), 0, maxIdx);
    }

    bool operator==(const Params&) const = default;
};

// The tempos a host can send.
inline constexpr double kMinBpm = 20.0;
inline constexpr double kMaxBpm = 400.0;

// The analysis window lasts as long at every rate, so the bins are as wide in Hz and the hops as long in seconds:
// 2048 points at 44.1 and 48 kHz (half that at 1x Fast), 4096 at 88.2 and 96 kHz, 8192 at 176.4 and 192 kHz.
inline constexpr int kMaxStftSize = 16384;

inline int stftSizeFor(const Params& p, double sampleRate) noexcept {
    const int size = p.choice(ParamId::quality) == static_cast<int>(QualityMode::fast1x) ? 1024 : 2048;
    const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 48000.0;
    const auto octaves = std::lround(std::log2(sr / 48000.0));
    return octaves >= 0 ? size << octaves : size >> -octaves;
}

constexpr int oversampleFactorFor(const Params& p) noexcept {
    const int q = p.choice(ParamId::quality);
    return q == static_cast<int>(QualityMode::ultra4x) ? 4 : (q == static_cast<int>(QualityMode::studio2x) ? 2 : 1);
}

std::optional<ParamId> findParam(std::string_view key);
float clampValue(const ParamSpec& s, float real);
float toNormalised(const ParamSpec& s, float real);
float fromNormalised(const ParamSpec& s, float normalised);
std::string formatValue(const ParamSpec& s, float real);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace cd
