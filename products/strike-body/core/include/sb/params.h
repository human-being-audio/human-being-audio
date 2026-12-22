// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The parameter table. The engine's Params, the plugin's host parameters, the editor's controls and the
// modulation destinations all derive from it, so a parameter is defined exactly once.
//
// Conventions (the studio kit's): a percentage is stored 0..1 (-1..1 when bipolar) and shown x100;
// `skew`: real = min + span * normalised^skew, and 0 means logarithmic; times are in milliseconds, and a
// decay is the time to fall 60 dB (not a one-pole time constant).
#pragma once

#include <hba/core/automation.h>

#include <hba/core/modulation.h>
#include <hba/core/value_text.h>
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

namespace sb {

inline constexpr int kModeCount = 24;
inline constexpr int kArticulationCount = 4;
inline constexpr int kMacroCount = 8;

enum class ParamKind : std::uint8_t { continuous, choice, toggle };
enum class Articulation : std::uint8_t { main = 0, ghost = 1, rim = 2, roll = 3 };
enum class BodyWave : std::uint8_t { pureSine = 0, warm909 = 1, triPunch = 2, subSquare = 3 };
enum class ShellModel : std::uint8_t {
    snareShell = 0,
    kirchhoffPlate = 1,
    drumhead = 2,
    metallicBar = 3,
    hollowPipe = 4,
    glassBell = 5
};
enum class MalletType : std::uint8_t {
    woodStick = 0,
    hardFelt = 1,
    metalHammer = 2,
    rimFlam = 3,
    skinThump = 4,
    laserSnap = 5
};
enum class WireColor : std::uint8_t { snareWire = 0, crushedMetal = 1, airSizzle = 2 };
enum class KeyTrackMode : std::uint8_t { kitMap = 0, chromatic = 1 };
enum class ChokeMode : std::uint8_t { splitSub = 0, poly4 = 1, mono = 2 };
enum class LayerSolo : std::uint8_t { none = 0, body = 1, shell = 2, wire = 3 };
// The LFO's timing: a lane mode without 1-Shot (the envelopes are the one-shots).
enum class LfoMode : std::uint8_t { sync = 0, retrig = 1, free = 2, freeRetrig = 3 };

enum class ParamId : std::uint8_t {
    // The eight assignable macros come first: hosts and controllers (Push, Live's device bank) map a
    // plug-in's first eight parameters to their first bank.
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Performance: each moves several of the parameters below by fixed amounts (sb/performance.h).
    punch,
    tight,
    metal,
    smack,
    // How hard the hit plays: the layers' gain and the shell's tension bend. Velocity reaches it through the
    // default route (sb::defaultRoutes), so a hit's Force is its velocity unless the player rewires it.
    force,

    // Fundamental Body
    bodyHz,
    bodyWave,
    bodyPhase,
    pitchDrop,
    pitchCurve,
    pitchTime,
    bodyDecay,
    bodyFm,
    bodyFmRatio,
    bodyLevel,

    // 24-mode Modal Shell
    shellModel,
    malletType,
    shellTune,
    shellTension,
    strikePos,
    shellStretch,
    shellDecay,
    shellDamp,
    shellSpread,
    shellOffsetMs,
    shellInvert,
    shellLevel,

    // Wire and Click
    wireColor,
    wireBuzz,
    clickAmt,
    clickTone,
    wireDuck,
    wireDuckMs,
    wireTone,
    wireDecay,
    wireWidth,
    wireOffsetMs,
    wireInvert,
    wireLevel,
    humanize,

    // Punch bus: Disperser, Scoop, Room, Drive, Output
    disperserAmt,
    disperserHz,
    drive,
    driveModel,
    scoopAmt,
    roomAmt,
    subMono,
    limiter,
    outputDb,

    // Modulators: two one-shot envelopes (drawn curves restarted per hit) and an LFO
    env1Time,
    env2Time,
    lfoShape,
    lfoMode,
    lfoRate,
    lfoHz,
    lfoPhase,

    // Setup: outside the initial banks
    keyTrack,
    // Kit mode: a Main hit softer than this plays as Ghost (0 never switches).
    ghostBelow,
    chokeMode,
    quality,
    bypass,
    bodyMute,
    shellMute,
    wireMute,
    layerSolo,
    dynamics,
    attackWidth,
    widthTime,
    clapHands,
    clapGap,
    clapTexture,

    count
};

inline constexpr std::size_t kParamCount = static_cast<std::size_t>(ParamId::count);

constexpr ParamId macroParam(int macro) { return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + macro); }

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

// Where a destination sits in the modulation menus.
enum class ParamGroup : std::uint8_t {
    macros,
    performance,
    body,
    shell,
    wire,
    click,
    punch,
    drive,
    output,
    modulators,
    setup
};
inline constexpr std::array<std::string_view, 11> kParamGroupNames{
    "Macros", "Performance", "Body", "Shell", "Wire", "Click", "Punch", "Drive", "Output", "Modulators", "Setup"};

struct ParamSpec {
    ParamId id = ParamId::bodyHz;
    std::string_view key;
    std::string_view name;
    ParamKind kind = ParamKind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    // real = min + (max - min) * normalised^skew; zero means logarithmic (hba::core::param_math).
    float skew = 1.0f;
    Unit unit = Unit::none;
    std::span<const std::string_view> choices = {};
    bool featured = true;
    // Modulation: how routes move it (automatic: octaves when logarithmic, round the circle in degrees,
    // otherwise in its units), how far a full-depth route reaches (0: two octaves, or half the range),
    // and when the engine reads it.
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    ParamGroup group = ParamGroup::setup;
    // Hz shown with its note ("185 Hz F#3") and typed as one ("G3").
    bool note = false;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;

    // How its value reads as text (hba/core/value_text.h): bipolar ranges carry a sign.
    constexpr hba::core::ValueStyle style() const { return {unit, min < 0.0f, note}; }
    bool automatable = true;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 4> bodyWave{"Pure Sine", "Warm Sine", "Tri-Punch", "Sub-Square"};
inline constexpr std::array<std::string_view, 6> shellModel{"Snare Shell",  "Kirchhoff Plate", "Drumhead",
                                                            "Metallic Bar", "Hollow Pipe",     "Glass Bell"};
inline constexpr std::array<std::string_view, 6> mallet{"Wood Stick", "Hard Felt",  "Metal Hammer",
                                                        "Rim Flam",   "Skin Thump", "Laser Snap"};
inline constexpr std::array<std::string_view, 3> wireColor{"Snare Wire", "Crushed Metal", "Air Sizzle"};
inline constexpr std::array<std::string_view, 11> driveModel{"Clip",         "Tube",      "West Fold",  "Fold",
                                                             "Sine",         "Parabolic", "Asym 7:1",   "Asym 4:1",
                                                             "Digital Wrap", "Rectifier", "Soft Bounce"};
inline constexpr std::array<std::string_view, 3> chokeMode{"Split Sub", "Poly 4", "Mono"};
inline constexpr std::array<std::string_view, 2> keyTrack{"Kit", "Chromatic"};
// The oversampling factor the drive stage runs at, at every host rate.
inline constexpr std::array<std::string_view, 3> quality{"2\xc3\x97", "4\xc3\x97", "8\xc3\x97"};
inline constexpr std::array<std::string_view, 4> clapHands{"Off", "Two", "Three", "Four"};
inline constexpr std::array<std::string_view, 4> layerSolo{"Off", "Body", "Shell", "Wire"};
// The LFO's built-in shapes (hba::dsp::LaneWaveform sine..drift); Custom plays its drawn curve.
inline constexpr std::array<std::string_view, 8> lfoShape{"Sine",   "Triangle", "Ramp up", "Ramp down",
                                                          "Square", "Steps",    "Custom",  "Drift"};
inline constexpr std::array<std::string_view, 4> lfoMode{"Sync", "Retrig", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<int, 3> kQualityFactors{2, 4, 8};

namespace detail {
constexpr ParamSpec ranged(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                           Unit unit, float skew, ModTiming timing, ParamGroup group, float reach = 0.0f) {
    ParamSpec s;
    s.id = id;
    s.key = key;
    s.name = name;
    s.min = min;
    s.max = max;
    s.def = def;
    s.unit = unit;
    s.skew = skew;
    s.timing = timing;
    s.group = group;
    s.modReach = reach;
    return s;
}
// A 0..1 (or -1..1) amount shown as a percentage.
constexpr ParamSpec amount(ParamId id, std::string_view key, std::string_view name, float def, ModTiming timing,
                           ParamGroup group, float min = 0.0f, float max = 1.0f) {
    return ranged(id, key, name, min, max, def, Unit::percent, 1.0f, timing, group);
}
constexpr ParamSpec pick(ParamId id, std::string_view key, std::string_view name,
                         std::span<const std::string_view> list, int def, ParamGroup group, bool featured = true) {
    ParamSpec s;
    s.id = id;
    s.key = key;
    s.name = name;
    s.kind = ParamKind::choice;
    s.max = static_cast<float>(list.size() - 1);
    s.def = static_cast<float>(def);
    s.choices = list;
    s.featured = featured;
    s.group = group;
    return s;
}
constexpr ParamSpec flag(ParamId id, std::string_view key, std::string_view name, bool def, ParamGroup group,
                         bool featured = true) {
    ParamSpec s = pick(id, key, name, choices::offOn, def ? 1 : 0, group, featured);
    s.kind = ParamKind::toggle;
    return s;
}
constexpr ParamSpec setup(ParamSpec s) {
    s.featured = false;
    return s;
}
constexpr ParamSpec unrouted(ParamSpec s) {
    s.mod = ModScale::none;
    return s;
}
constexpr ParamSpec noted(ParamSpec s) {
    s.note = true;
    return s;
}
constexpr ParamSpec macro(ParamId id, std::string_view key, std::string_view name) {
    return unrouted(amount(id, key, name, 0.0f, ModTiming::block, ParamGroup::macros));
}
constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}
} // namespace detail

// Times convert from the engine's time constants at ln(1000) = 6.9078 (a decay's
// -60 dB point); see sb/performance.h. Mutate (detail::mutates) varies the body, its pitch drop, the mallet, the shell,
// the click's tone, the wire, the disperser, scoop and room; the layers are lined up again after it
// (PluginModel::finishMutation). It leaves alone the levels, mutes and solo, the output, limiter and Bypass, choke, key
// tracking and Quality.
inline constexpr auto kParams = hba::core::hostTable(
    std::array<ParamSpec, kParamCount>{{
        detail::macro(ParamId::macro1, "macro1", "Macro 1"),
        detail::macro(ParamId::macro2, "macro2", "Macro 2"),
        detail::macro(ParamId::macro3, "macro3", "Macro 3"),
        detail::macro(ParamId::macro4, "macro4", "Macro 4"),
        detail::macro(ParamId::macro5, "macro5", "Macro 5"),
        detail::macro(ParamId::macro6, "macro6", "Macro 6"),
        detail::macro(ParamId::macro7, "macro7", "Macro 7"),
        detail::macro(ParamId::macro8, "macro8", "Macro 8"),

        detail::amount(ParamId::punch, "punch", "Punch", 0.0f, ModTiming::sample, ParamGroup::performance),
        detail::amount(ParamId::tight, "tight", "Tight", 0.0f, ModTiming::hit, ParamGroup::performance, -1.0f, 1.0f),
        detail::amount(ParamId::metal, "metal", "Metal", 0.0f, ModTiming::hit, ParamGroup::performance),
        detail::amount(ParamId::smack, "smack", "Smack", 0.0f, ModTiming::block, ParamGroup::performance),
        detail::ranged(ParamId::force, "force", "Force", 0.0f, 1.0f, 1.0f, Unit::percent, 1.0f, ModTiming::hit,
                       ParamGroup::performance, 1.0f),

        detail::mutates(0.064f,
                        detail::noted(detail::ranged(ParamId::bodyHz, "bodyHz", "Body Hz", 32.0f, 360.0f, 185.0f,
                                                     Unit::hz, 0.0f, ModTiming::sample, ParamGroup::body))),
        detail::mutates(
            0.285f, detail::pick(ParamId::bodyWave, "bodyWave", "Body Wave", choices::bodyWave, 1, ParamGroup::body)),
        detail::ranged(ParamId::bodyPhase, "bodyPhase", "Start Phase", 0.0f, 360.0f, 90.0f, Unit::degrees, 1.0f,
                       ModTiming::hit, ParamGroup::body),
        detail::mutates(0.17f, detail::ranged(ParamId::pitchDrop, "pitchDrop", "Pitch Drop", 0.0f, 36.0f, 19.0f,
                                              Unit::semitones, 4.0f / 3.0f, ModTiming::sample, ParamGroup::body)),
        detail::mutates(0.28f, detail::amount(ParamId::pitchCurve, "pitchCurve", "Drop Curve", 0.55f, ModTiming::sample,
                                              ParamGroup::body)),
        // The time the drop takes to fall to -60 dB of its depth, whatever Drop Curve's shape.
        detail::mutates(0.057f, detail::ranged(ParamId::pitchTime, "pitchTime", "Drop Time", 3.0f, 1000.0f, 35.7f,
                                               Unit::ms, 0.0f, ModTiming::hit, ParamGroup::body)),
        detail::ranged(ParamId::bodyDecay, "bodyDecay", "Body Decay", 150.0f, 8000.0f, 1070.0f, Unit::ms, 0.0f,
                       ModTiming::hit, ParamGroup::body),
        detail::mutates(
            0.24f, detail::amount(ParamId::bodyFm, "bodyFm", "Body FM", 0.18f, ModTiming::sample, ParamGroup::body)),
        detail::ranged(ParamId::bodyFmRatio, "bodyFmRatio", "FM Ratio", 1.0f, 7.0f, 2.35f, Unit::ratio, 0.0f,
                       ModTiming::sample, ParamGroup::body, 1.0f),
        detail::amount(ParamId::bodyLevel, "bodyLevel", "Body Level", 0.9f, ModTiming::sample, ParamGroup::body),

        detail::pick(ParamId::shellModel, "shellModel", "Shell Model", choices::shellModel, 0, ParamGroup::shell),
        detail::mutates(
            0.375f, detail::pick(ParamId::malletType, "malletType", "Mallet", choices::mallet, 0, ParamGroup::shell)),
        detail::mutates(0.125f, detail::ranged(ParamId::shellTune, "shellTune", "Shell Tune", -24.0f, 24.0f, 4.0f,
                                               Unit::semitones, 1.0f, ModTiming::hit, ParamGroup::shell)),
        detail::mutates(0.30f, detail::amount(ParamId::shellTension, "shellTension", "Tension", 0.48f,
                                              ModTiming::sample, ParamGroup::shell)),
        detail::mutates(0.36f, detail::amount(ParamId::strikePos, "strikePos", "Strike Pos", 0.34f, ModTiming::hit,
                                              ParamGroup::shell)),
        detail::mutates(0.19f, detail::amount(ParamId::shellStretch, "shellStretch", "Stretch", 0.0f, ModTiming::hit,
                                              ParamGroup::shell, -0.5f, 1.0f)),
        // The shell's fundamental (its longest mode) falling 60 dB.
        detail::ranged(ParamId::shellDecay, "shellDecay", "Shell Decay", 150.0f, 10000.0f, 1210.0f, Unit::ms, 0.0f,
                       ModTiming::hit, ParamGroup::shell),
        detail::mutates(0.24f, detail::amount(ParamId::shellDamp, "shellDamp", "Hi Damp", 0.44f, ModTiming::hit,
                                              ParamGroup::shell)),
        detail::amount(ParamId::shellSpread, "shellSpread", "Spread", 0.38f, ModTiming::hit, ParamGroup::shell),
        detail::ranged(ParamId::shellOffsetMs, "shellOffsetMs", "Shell Align", -5.0f, 5.0f, 0.0f, Unit::ms, 1.0f,
                       ModTiming::block, ParamGroup::shell),
        detail::flag(ParamId::shellInvert, "shellInvert", "Shell Polarity", false, ParamGroup::shell),
        detail::amount(ParamId::shellLevel, "shellLevel", "Shell Level", 0.74f, ModTiming::sample, ParamGroup::shell),

        detail::pick(ParamId::wireColor, "wireColor", "Wire Color", choices::wireColor, 0, ParamGroup::wire),
        detail::mutates(0.32f, detail::amount(ParamId::wireBuzz, "wireBuzz", "Wire Buzz", 0.36f, ModTiming::sample,
                                              ParamGroup::wire)),
        detail::amount(ParamId::clickAmt, "clickAmt", "Click", 0.68f, ModTiming::sample, ParamGroup::click),
        detail::mutates(0.11f, detail::ranged(ParamId::clickTone, "clickTone", "Click Tone", 800.0f, 12000.0f, 4800.0f,
                                              Unit::hz, 0.0f, ModTiming::sample, ParamGroup::click)),
        detail::amount(ParamId::wireDuck, "wireDuck", "Wire Duck", 0.75f, ModTiming::sample, ParamGroup::wire),
        // The duck recovering to within 0.1% (-60 dB) of no duck.
        detail::ranged(ParamId::wireDuckMs, "wireDuckMs", "Duck Time", 15.0f, 250.0f, 72.5f, Unit::ms, 0.0f,
                       ModTiming::hit, ParamGroup::wire),
        detail::mutates(0.094f, detail::ranged(ParamId::wireTone, "wireTone", "Wire Tone", 600.0f, 14000.0f, 6000.0f,
                                               Unit::hz, 0.0f, ModTiming::sample, ParamGroup::wire)),
        detail::ranged(ParamId::wireDecay, "wireDecay", "Wire Decay", 120.0f, 6000.0f, 1140.0f, Unit::ms, 0.0f,
                       ModTiming::hit, ParamGroup::wire),
        detail::amount(ParamId::wireWidth, "wireWidth", "Wire Width", 0.48f, ModTiming::sample, ParamGroup::wire),
        detail::ranged(ParamId::wireOffsetMs, "wireOffsetMs", "Wire Align", -5.0f, 5.0f, 0.0f, Unit::ms, 1.0f,
                       ModTiming::block, ParamGroup::wire),
        detail::flag(ParamId::wireInvert, "wireInvert", "Wire Polarity", false, ParamGroup::wire),
        detail::amount(ParamId::wireLevel, "wireLevel", "Wire Level", 0.72f, ModTiming::sample, ParamGroup::wire),
        detail::amount(ParamId::humanize, "humanize", "Humanize", 0.0f, ModTiming::hit, ParamGroup::performance),

        detail::amount(ParamId::disperserAmt, "disperserAmt", "Disperser", 0.28f, ModTiming::block, ParamGroup::punch),
        detail::mutates(0.094f, detail::ranged(ParamId::disperserHz, "disperserHz", "Disperser Hz", 70.0f, 2400.0f,
                                               380.0f, Unit::hz, 0.0f, ModTiming::block, ParamGroup::punch)),
        detail::amount(ParamId::drive, "drive", "Drive", 0.42f, ModTiming::block, ParamGroup::drive),
        detail::pick(ParamId::driveModel, "driveModel", "Shaper", choices::driveModel, 0, ParamGroup::drive),
        detail::mutates(0.14f, detail::amount(ParamId::scoopAmt, "scoopAmt", "Scoop", 0.2f, ModTiming::block,
                                              ParamGroup::punch, -1.0f, 1.0f)),
        // A full-depth route moves the room across its whole range (a Room macro takes a dry preset all the way in).
        detail::mutates(0.16f, detail::ranged(ParamId::roomAmt, "roomAmt", "Room", 0.0f, 1.0f, 0.14f, Unit::percent,
                                              1.0f, ModTiming::block, ParamGroup::punch, 1.0f)),
        detail::flag(ParamId::subMono, "subMono", "Mono Below", true, ParamGroup::output),
        detail::flag(ParamId::limiter, "limiter", "Limiter", true, ParamGroup::output),
        detail::ranged(ParamId::outputDb, "outputDb", "Output", -18.0f, 6.0f, -1.5f, Unit::dB, 1.0f, ModTiming::block,
                       ParamGroup::output),

        detail::unrouted(detail::ranged(ParamId::env1Time, "env1Time", "Env 1 Time", 5.0f, 5000.0f, 300.0f, Unit::ms,
                                        0.0f, ModTiming::hit, ParamGroup::modulators)),
        detail::unrouted(detail::ranged(ParamId::env2Time, "env2Time", "Env 2 Time", 5.0f, 5000.0f, 80.0f, Unit::ms,
                                        0.0f, ModTiming::hit, ParamGroup::modulators)),
        detail::pick(ParamId::lfoShape, "lfoShape", "LFO Shape", choices::lfoShape, 0, ParamGroup::modulators, false),
        detail::pick(ParamId::lfoMode, "lfoMode", "LFO Mode", choices::lfoMode, 1, ParamGroup::modulators, false),
        detail::pick(ParamId::lfoRate, "lfoRate", "LFO Length", hba::dsp::kLaneRateLabels, 9, ParamGroup::modulators,
                     false),
        detail::setup(detail::unrouted(detail::ranged(ParamId::lfoHz, "lfoHz", "LFO Rate (Hz)", hba::dsp::kLaneMinHz,
                                                      hba::dsp::kLaneMaxHz, 4.0f, Unit::hz, 0.0f, ModTiming::block,
                                                      ParamGroup::modulators))),
        detail::setup(detail::unrouted(detail::ranged(ParamId::lfoPhase, "lfoPhase", "LFO Phase", 0.0f, 360.0f, 0.0f,
                                                      Unit::degrees, 1.0f, ModTiming::block, ParamGroup::modulators))),

        detail::pick(ParamId::keyTrack, "keyTrack", "Key Mode", choices::keyTrack, 0, ParamGroup::setup, false),
        detail::setup(detail::unrouted(detail::amount(ParamId::ghostBelow, "ghostBelow", "Ghost below", 0.36f,
                                                      ModTiming::hit, ParamGroup::setup))),
        detail::pick(ParamId::chokeMode, "chokeMode", "Choke", choices::chokeMode, 0, ParamGroup::setup, false),
        detail::pick(ParamId::quality, "quality", "Quality", choices::quality, 1, ParamGroup::setup, false),
        detail::flag(ParamId::bypass, "bypass", "Bypass", false, ParamGroup::setup, false),
        detail::flag(ParamId::bodyMute, "bodyMute", "Body Mute", false, ParamGroup::setup, false),
        detail::flag(ParamId::shellMute, "shellMute", "Shell Mute", false, ParamGroup::setup, false),
        detail::flag(ParamId::wireMute, "wireMute", "Wire Mute", false, ParamGroup::setup, false),
        detail::pick(ParamId::layerSolo, "layerSolo", "Layer Solo", choices::layerSolo, 0, ParamGroup::setup, false),

        detail::amount(ParamId::dynamics, "dynamics", "Dynamics", 0.0f, ModTiming::hit, ParamGroup::performance),
        detail::amount(ParamId::attackWidth, "attackWidth", "Attack Width", 0.0f, ModTiming::hit, ParamGroup::wire),
        detail::ranged(ParamId::widthTime, "widthTime", "Width Time", 0.0f, 200.0f, 0.0f, Unit::ms, 1.0f,
                       ModTiming::hit, ParamGroup::wire),
        detail::pick(ParamId::clapHands, "clapHands", "Clap Hands", choices::clapHands, 0, ParamGroup::wire, false),
        detail::ranged(ParamId::clapGap, "clapGap", "Clap Gap", 3.0f, 30.0f, 11.0f, Unit::ms, 1.0f, ModTiming::hit,
                       ParamGroup::wire),
        detail::amount(ParamId::clapTexture, "clapTexture", "Clap Texture", 0.4f, ModTiming::hit, ParamGroup::wire),
    }},
    {"quality"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);

constexpr const ParamSpec& spec(ParamId id) { return kParams[static_cast<std::size_t>(id)]; }

namespace detail {
constexpr int featuredCount() {
    int n = 0;
    for (const auto& p : kParams)
        n += p.featured ? 1 : 0;
    return n;
}
constexpr bool tableIsValid() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& p = kParams[i];
        if (static_cast<std::size_t>(p.id) != i || p.key.empty() || p.name.empty())
            return false;
        if (!(p.min < p.max) || p.def < p.min || p.def > p.max || p.skew < 0.0f)
            return false;
        if (p.skew == 0.0f && p.min <= 0.0f)
            return false;
        if (p.kind != ParamKind::continuous && p.choices.size() != static_cast<std::size_t>(p.max) + 1)
            return false;
        if (p.kind == ParamKind::continuous && p.unit == Unit::percent &&
            !((p.min == 0.0f || p.min == -1.0f || p.min == -0.5f) && p.max == 1.0f))
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (kParams[j].key == p.key)
                return false;
    }
    return true;
}
} // namespace detail
static_assert(detail::tableIsValid(), "parameter table is inconsistent");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7 &&
                  spec(ParamId::macro8).key == "macro8" && spec(macroParam(3)).key == "macro4",
              "the eight macros are the first eight parameters");
static_assert(spec(ParamId::layerSolo).key == "layerSolo" && spec(ParamId::bodyHz).key == "bodyHz" &&
                  spec(ParamId::outputDb).key == "outputDb" && spec(ParamId::lfoPhase).key == "lfoPhase",
              "kParams order must match ParamId");
static_assert(spec(ParamId::force).key == "force" && spec(ParamId::ghostBelow).key == "ghostBelow" &&
                  spec(ParamId::force).featured && !spec(ParamId::ghostBelow).featured,
              "kParams order must match ParamId");
static_assert(!spec(ParamId::keyTrack).featured && !spec(ParamId::chokeMode).featured &&
                  !spec(ParamId::quality).featured && !spec(ParamId::bypass).featured &&
                  !spec(ParamId::bodyMute).featured && !spec(ParamId::layerSolo).featured,
              "setup choices are outside the initial banks");
static_assert(choices::lfoShape.size() == static_cast<std::size_t>(hba::dsp::LaneWaveform::drift) + 1);
inline constexpr int kFeaturedCount = detail::featuredCount();

// Real parameter values, indexed by ParamId. Choices and toggles hold their index.
struct Params {
    std::array<float, kParamCount> values{};

    static constexpr Params defaults() {
        Params p;
        for (std::size_t i = 0; i < kParamCount; ++i)
            p.values[i] = kParams[i].def;
        return p;
    }

    constexpr float operator[](ParamId id) const { return values[static_cast<std::size_t>(id)]; }
    constexpr float& operator[](ParamId id) { return values[static_cast<std::size_t>(id)]; }
    float real(ParamId id) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        return static_cast<int>(std::lround(values[static_cast<std::size_t>(id)]));
    }
    bool flag(ParamId id) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)] >= 0.5f; }
    void set(ParamId id, float realVal) noexcept HBA_NONBLOCKING { values[static_cast<std::size_t>(id)] = realVal; }
    bool operator==(const Params&) const = default;
};

// The table as a list (in ParamId order) and a parameter by key.
const std::array<ParamSpec, kParamCount>& paramSpecs();
const ParamSpec* findParam(std::string_view key);

float clampValue(const ParamSpec& spec, float real) noexcept HBA_NONBLOCKING;
float toNormalised(const ParamSpec& spec, float real) noexcept HBA_NONBLOCKING;
float fromNormalised(const ParamSpec& spec, float norm) noexcept HBA_NONBLOCKING;

// "185 Hz F#3", "+0.50 ms", "-1.5 dB", "20%", "Snare Wire": what the host and the editor show.
std::string formatValue(const ParamSpec& spec, float real);
// A typed value, read the way formatValue writes it and in the other spellings hba/core/value_text.h
// accepts ("2.4k", "G3", "0.35 s"), or a choice's name; clamped to the range. Nothing if unreadable.
std::optional<float> parseValueText(const ParamSpec& spec, std::string_view text);
// "F#3": the nearest note's name.
std::string hzToNoteTag(float hz);

} // namespace sb
