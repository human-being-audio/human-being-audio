// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Single source of truth for Cutline's parameter contract. Order is the automation contract: the eight macros come
// first (the bank Ableton Live and Push show first), then the groove, the scene and the MIDI Slicer, the PLAY pad,
// and the two Motion modulators.
#pragma once

#include <hba/core/automation.h>

#include "cl/kit.h"

#include <hba/core/drum_map.h>
#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/value_text.h>
#include <hba/dsp/lane_math.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace cl {

inline constexpr int kMacroCount = 8;
inline constexpr int kMotionCount = 2;
inline constexpr int kPerfPadCount = 6;
inline constexpr int kSceneCount = 4;

enum class ParamId : std::uint8_t {
    // Bank 1: the macros
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 2: the groove
    density,
    swing,
    dynamics,
    velocity,
    gateLen,
    shiftMs,
    fillEvery,
    fillNow,

    // Bank 3: scenes and the MIDI Slicer
    scene,
    seqRate, // 0.5x, 1x, 2x
    sceneQuantize,
    engineMode,
    noteMap,
    slicerStyle,
    strumMs,
    slicerLatch,

    // Bank 4: the PLAY pad
    padProgram, // 0..5: Repeat, Roll, Density, Rate, Drop, Fill
    padX,
    padY,
    padTouch,
    padHold,
    padMidi,
    padCcMode,
    ccThinMs,

    // The audition sound
    audition,
    auditionGain,

    // The Motion modulators: what routes may move first, then their settings
    motion1Speed,
    motion1Phase,
    motion1Swing,
    motion1Depth,
    motion1Shape,
    motion1Length,
    motion1Feel,
    motion1Send,
    motion2Speed,
    motion2Phase,
    motion2Swing,
    motion2Depth,
    motion2Shape,
    motion2Length,
    motion2Feel,
    motion2Send,

    // The kit: each lane's voice, in kit::Field order (cl/kit.h), then the bus it plays through
    voice1Engine,
    voice1Pitch,
    voice1Decay,
    voice1Level,
    voice1Character,
    voice1ToneA,
    voice1ToneB,
    voice1Sweep,
    voice1SweepTime,
    voice1Pan,
    voice1Filter,
    voice2Engine,
    voice2Pitch,
    voice2Decay,
    voice2Level,
    voice2Character,
    voice2ToneA,
    voice2ToneB,
    voice2Sweep,
    voice2SweepTime,
    voice2Pan,
    voice2Filter,
    voice3Engine,
    voice3Pitch,
    voice3Decay,
    voice3Level,
    voice3Character,
    voice3ToneA,
    voice3ToneB,
    voice3Sweep,
    voice3SweepTime,
    voice3Pan,
    voice3Filter,
    voice4Engine,
    voice4Pitch,
    voice4Decay,
    voice4Level,
    voice4Character,
    voice4ToneA,
    voice4ToneB,
    voice4Sweep,
    voice4SweepTime,
    voice4Pan,
    voice4Filter,
    voice5Engine,
    voice5Pitch,
    voice5Decay,
    voice5Level,
    voice5Character,
    voice5ToneA,
    voice5ToneB,
    voice5Sweep,
    voice5SweepTime,
    voice5Pan,
    voice5Filter,
    voice6Engine,
    voice6Pitch,
    voice6Decay,
    voice6Level,
    voice6Character,
    voice6ToneA,
    voice6ToneB,
    voice6Sweep,
    voice6SweepTime,
    voice6Pan,
    voice6Filter,
    voice7Engine,
    voice7Pitch,
    voice7Decay,
    voice7Level,
    voice7Character,
    voice7ToneA,
    voice7ToneB,
    voice7Sweep,
    voice7SweepTime,
    voice7Pan,
    voice7Filter,
    voice8Engine,
    voice8Pitch,
    voice8Decay,
    voice8Level,
    voice8Character,
    voice8ToneA,
    voice8ToneB,
    voice8Sweep,
    voice8SweepTime,
    voice8Pan,
    voice8Filter,
    busFilter,
    busCutoff,
    busResonance,
    busDrive,
    busGlue,
    busPump,
    eqLowHz,
    eqLowDb,
    eqHighHz,
    eqHighDb,
    keysMode,
    keysLane,
    voice1Output,
    voice2Output,
    voice3Output,
    voice4Output,
    voice5Output,
    voice6Output,
    voice7Output,
    voice8Output,

    count
};

inline constexpr int kParamCount = static_cast<int>(ParamId::count);

constexpr ParamId macroParam(int k) noexcept { return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + k); }

enum class MotionField : std::uint8_t { speed, phase, swing, depth, shape, length, feel, send };
inline constexpr int kMotionFieldCount = 8;
constexpr ParamId motionParam(int motion, MotionField field) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::motion1Speed) + motion * kMotionFieldCount +
                                static_cast<int>(field));
}
// The modulator a Motion parameter belongs to (0..1), or -1.
constexpr int motionOf(ParamId id) noexcept {
    const int i = static_cast<int>(id) - static_cast<int>(ParamId::motion1Speed);
    return i >= 0 && i < kMotionCount * kMotionFieldCount ? i / kMotionFieldCount : -1;
}

// A lane's voice control (cl/kit.h), and the lane a parameter's voice is, or -1.
constexpr ParamId voiceParam(int lane, kit::Field field) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::voice1Engine) + lane * kit::kFieldCount +
                                static_cast<int>(field));
}
constexpr int voiceOf(ParamId id) noexcept {
    const int i = static_cast<int>(id) - static_cast<int>(ParamId::voice1Engine);
    return i >= 0 && i < kit::kVoiceCount * kit::kFieldCount ? i / kit::kFieldCount : -1;
}
constexpr kit::Field fieldOf(ParamId id) noexcept {
    return static_cast<kit::Field>((static_cast<int>(id) - static_cast<int>(ParamId::voice1Engine)) % kit::kFieldCount);
}
constexpr ParamId voiceOutputParam(int lane) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::voice1Output) + std::clamp(lane, 0, kit::kVoiceCount - 1));
}

// Where a Motion modulator sends its value besides its routes: nowhere, a MIDI CC, channel pressure or pitch bend.
enum class MotionSend : std::uint8_t { off = 0, cc74 = 1, cc1 = 2, cc11 = 3, cc71 = 4, pressure = 5, pitchBend = 6 };
inline constexpr int kMotionSendCount = 7;

enum class EngineMode : std::uint8_t { drum = 0, slicer = 1 };
using NoteMap = hba::core::drums::Kit;
inline constexpr int kNoteMapCount = hba::core::drums::count;
enum class SlicerStyle : std::uint8_t { stabChop = 0, strumFlam = 1, breakArp = 2, bassStab = 3, clipSlice = 4 };
enum class SeqRate : std::uint8_t { half = 0, normal = 1, doubleTime = 2 };
enum class Quantize : std::uint8_t { instant = 0, sixteenth = 1, quarter = 2, oneBar = 3 };
enum class PadProgram : std::uint8_t { repeat = 0, roll = 1, density = 2, rate = 3, drop = 4, fill = 5 };
enum class KeysMode : std::uint8_t { off = 0, lanes = 1, pitch = 2, rnd = 3, roll = 4, flam = 5 };
enum class PadCcMode : std::uint8_t { off = 0, cc74AndCc1 = 1, cc74AndVel = 2, cc1AndAt = 3 };

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

// The sections of the destination menus.
enum class ParamGroup : std::uint8_t {
    macros,
    groove,
    slicer,
    pad,
    sound,
    motion1,
    motion2,
    voice1, // the kit's voices, lane by lane
    voice2,
    voice3,
    voice4,
    voice5,
    voice6,
    voice7,
    voice8,
    bus,
};
inline constexpr std::array<std::string_view, 16> kParamGroupNames{
    "Macros", "Groove", "MIDI Slicer", "PLAY",       "Sound",    "Motion 1", "Motion 2", "Kick",
    "Snare",  "Ghost",  "Clap",        "Closed hat", "Open hat", "Perc A",   "Perc B",   "Bus"};
constexpr ParamGroup voiceGroup(int lane) noexcept {
    return static_cast<ParamGroup>(static_cast<int>(ParamGroup::voice1) + std::clamp(lane, 0, kit::kVoiceCount - 1));
}

struct ParamSpec {
    std::string_view key;  // stable: presets, sessions and the host's parameter IDs
    std::string_view name; // "Density"
    ParamKind kind = ParamKind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    Unit unit = Unit::none;
    // real = min + (max - min) * normalised^skew; zero means logarithmic (hba::core::param_math).
    float skew = 1.0f;
    std::span<const std::string_view> choices = {};
    bool featured = true;
    // Modulation (hba/core/modulation.h): how routes move it (none keeps it out of reach; choices and toggles never
    // are), how far a full-depth route reaches in its own units (or octaves, or degrees), and when the engine reads
    // it: every block, at its start.
    ModScale mod = ModScale::none;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    ParamGroup group = ParamGroup::groove;
    // Hz only: the nearest note follows the frequency ("52.0 Hz G#1"), and a note name typed reads as its pitch.
    bool note = false;
    // How far Mutate may move it, a share of its travel at full amount (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;

    // How its value reads as text (hba/core/value_text.h): bipolar ranges carry a sign.
    constexpr hba::core::ValueStyle style() const { return {unit, min < 0.0f, note}; }
    bool automatable = true;
    // Which release it came with, counted from 1. An Audio Unit lists its parameters by this first, so a row added
    // after a release takes one more than any it shipped, and every older parameter keeps its place in the host's list.
    int versionHint = 1;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 5> fillEvery{"Off", "2 bars", "4 bars", "8 bars", "16 bars"};
inline constexpr std::array<std::string_view, 2> engineMode{"Drums", "MIDI Slicer"};
inline constexpr auto& noteMap = hba::core::drums::names;
inline constexpr std::array<std::string_view, 5> slicerStyle{"Stab Chop", "Strum / Flam", "Break Arp", "Bass / Stab",
                                                             "Clip Slice"};
inline constexpr std::array<std::string_view, 3> seqRate{"0.5×", "1×", "2×"};
inline constexpr std::array<std::string_view, 4> scene{"A", "B", "C", "D"};
inline constexpr std::array<std::string_view, 4> sceneQuantize{"Instant", "1/16", "1/4", "1 bar"};
inline constexpr std::array<std::string_view, kPerfPadCount> padProgram{"Repeat", "Roll", "Density",
                                                                        "Rate",   "Drop", "Fill"};
inline constexpr std::array<std::string_view, 4> padCcMode{"Off", "CC74 + CC1", "CC74 + Vel", "CC1 + AT"};
inline constexpr std::array<std::string_view, 4> ccThinMs{"1 ms", "2 ms", "4 ms", "8 ms"};
// The shared lane shapes a Motion modulator plays (hba::dsp::LaneWaveform sine..custom).
inline constexpr std::array<std::string_view, 7> motionShape{"Sine",   "Triangle", "Ramp up", "Ramp down",
                                                             "Square", "Steps",    "Custom"};
inline constexpr std::array<std::string_view, 11> motionLength{
    "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32"};
inline constexpr std::array<std::string_view, 3> motionFeel{"Straight", "Dotted", "Triplet"};
inline constexpr std::array<std::string_view, kMotionSendCount> motionSend{"Off",  "CC74",     "CC1",       "CC11",
                                                                           "CC71", "Pressure", "Pitch bend"};
inline constexpr auto& voiceEngine = kit::kEngineNames;
inline constexpr auto& busFilter = kit::kBusFilterNames;
inline constexpr std::array<std::string_view, 6> keysMode{"Off", "Lanes", "Pitch", "RND", "Roll", "Flam"};
inline constexpr std::array<std::string_view, kit::kVoiceCount> keysLane{"Kick",       "Snare",    "Ghost",  "Clap",
                                                                         "Closed hat", "Open hat", "Perc A", "Perc B"};
inline constexpr auto& voiceOutput = kit::kOutputNames;
} // namespace choices

inline constexpr std::array<double, 3> kSeqRateMultipliers{0.5, 1.0, 2.0};
inline constexpr std::array<double, 4> kCcThinMsValues{1.0, 2.0, 4.0, 8.0};
// A Motion modulator's length choice of a new instance: 1 bar.
inline constexpr int kMotionDefaultLength = 5;

namespace detail {
constexpr ParamSpec amount(std::string_view key, std::string_view name, float def, ParamGroup group,
                           float reach = 1.0f) {
    return {.key = key,
            .name = name,
            .def = def,
            .unit = Unit::percent,
            .mod = ModScale::linear,
            .modReach = reach,
            .group = group};
}
constexpr ParamSpec ranged(std::string_view key, std::string_view name, float min, float max, float def, Unit unit,
                           ParamGroup group, ModScale mod = ModScale::linear, float reach = 0.0f) {
    return {.key = key,
            .name = name,
            .min = min,
            .max = max,
            .def = def,
            .unit = unit,
            .mod = mod,
            .modReach = reach,
            .group = group};
}
constexpr ParamSpec toggle(std::string_view key, std::string_view name, bool def, ParamGroup group,
                           bool featured = true) {
    return {.key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = choices::offOn,
            .featured = featured,
            .group = group};
}
constexpr ParamSpec choice(std::string_view key, std::string_view name, std::span<const std::string_view> list, int def,
                           ParamGroup group, bool featured = true) {
    return {.key = key,
            .name = name,
            .kind = ParamKind::choice,
            .max = static_cast<float>(list.size() - 1),
            .def = static_cast<float>(def),
            .choices = list,
            .featured = featured,
            .group = group};
}
constexpr ParamSpec macro(std::string_view key, std::string_view name) {
    return {.key = key, .name = name, .unit = Unit::percent, .group = ParamGroup::macros};
}
constexpr ParamSpec hinted(int versionHint, ParamSpec s) {
    s.versionHint = versionHint;
    return s;
}
constexpr ParamSpec unrouted(ParamSpec s) {
    s.mod = ModScale::none;
    return s;
}
constexpr ParamSpec setup(ParamSpec s) {
    s.featured = false;
    return s;
}
constexpr ParamSpec logarithmic(ParamSpec s) {
    s.skew = 0.0f;
    return s;
}
} // namespace detail

#define CL_MOTION(n, group)                                                                                            \
    detail::logarithmic(detail::ranged("motion" #n "Speed", "Motion " #n " Speed", hba::dsp::kLaneSpeedMin,            \
                                       hba::dsp::kLaneSpeedMax, 1.0f, Unit::ratio, group, ModScale::octaves, 2.0f)),   \
        detail::ranged("motion" #n "Phase", "Motion " #n " Phase", 0.0f, 360.0f, 0.0f, Unit::degrees, group,           \
                       ModScale::wrap, 180.0f),                                                                        \
        detail::ranged("motion" #n "Swing", "Motion " #n " Swing", hba::dsp::kLaneSwingMin, hba::dsp::kLaneSwingMax,   \
                       0.5f, Unit::percent, group, ModScale::linear, 0.25f),                                           \
        detail::ranged("motion" #n "Depth", "Motion " #n " Depth", -1.0f, 1.0f, 1.0f, Unit::percent, group,            \
                       ModScale::linear, 1.0f),                                                                        \
        detail::choice("motion" #n "Shape", "Motion " #n " Shape", choices::motionShape, 0, group, false),             \
        detail::choice("motion" #n "Length", "Motion " #n " Length", choices::motionLength, kMotionDefaultLength,      \
                       group, false),                                                                                  \
        detail::choice("motion" #n "Feel", "Motion " #n " Feel", choices::motionFeel, 0, group, false),                \
        detail::choice("motion" #n "Send", "Motion " #n " Send", choices::motionSend, 0, group, false)

inline constexpr std::array<ParamSpec, static_cast<std::size_t>(ParamId::voice1Engine)> kBaseRows{{
    detail::macro("macro1", "Macro 1"),
    detail::macro("macro2", "Macro 2"),
    detail::macro("macro3", "Macro 3"),
    detail::macro("macro4", "Macro 4"),
    detail::macro("macro5", "Macro 5"),
    detail::macro("macro6", "Macro 6"),
    detail::macro("macro7", "Macro 7"),
    detail::macro("macro8", "Macro 8"),

    detail::amount("density", "Density", 0.50f, ParamGroup::groove),
    detail::amount("swing", "Swing", 0.0f, ParamGroup::groove),
    detail::amount("dynamics", "Dynamics", 0.50f, ParamGroup::groove),
    detail::ranged("velocity", "Velocity", 0.0f, 2.0f, 1.0f, Unit::percent, ParamGroup::groove, ModScale::linear, 1.0f),
    detail::amount("gateLen", "Gate", 0.60f, ParamGroup::groove),
    detail::ranged("shiftMs", "Shift", -25.0f, 25.0f, 0.0f, Unit::ms, ParamGroup::groove, ModScale::linear, 25.0f),
    detail::choice("fillEvery", "Fill", choices::fillEvery, 0, ParamGroup::groove),
    detail::toggle("fillNow", "Fill now", false, ParamGroup::groove),

    detail::choice("scene", "Scene", choices::scene, 0, ParamGroup::groove),
    detail::choice("seqRate", "Rate", choices::seqRate, 1, ParamGroup::groove),
    detail::choice("sceneQuantize", "Scene quantize", choices::sceneQuantize, 3, ParamGroup::groove, false),
    detail::choice("engineMode", "Mode", choices::engineMode, 0, ParamGroup::slicer, false),
    detail::choice("noteMap", "Kit map", choices::noteMap, 0, ParamGroup::sound, false),
    detail::choice("slicerStyle", "Slicer", choices::slicerStyle, 0, ParamGroup::slicer),
    detail::ranged("strumMs", "Strum", 0.0f, 45.0f, 14.0f, Unit::ms, ParamGroup::slicer, ModScale::linear, 45.0f),
    detail::toggle("slicerLatch", "Hold MIDI", false, ParamGroup::slicer, false),

    detail::choice("padProgram", "Pad program", choices::padProgram, 0, ParamGroup::pad),
    detail::unrouted(detail::amount("padX", "Pad X", 0.50f, ParamGroup::pad)),
    detail::unrouted(detail::amount("padY", "Pad Y", 0.50f, ParamGroup::pad)),
    detail::toggle("padTouch", "Pad touch", false, ParamGroup::pad),
    detail::toggle("padHold", "Hold", false, ParamGroup::pad),
    detail::toggle("padMidi", "Pad MIDI", false, ParamGroup::pad, false),
    detail::choice("padCcMode", "XY to CC", choices::padCcMode, 0, ParamGroup::pad, false),
    detail::choice("ccThinMs", "CC rate", choices::ccThinMs, 1, ParamGroup::pad, false),

    detail::toggle("audition", "Audition", true, ParamGroup::sound, false),
    detail::setup(detail::unrouted(
        detail::ranged("auditionGain", "Audition level", -36.0f, 0.0f, -6.0f, Unit::dB, ParamGroup::sound))),

    CL_MOTION(1, ParamGroup::motion1),
    CL_MOTION(2, ParamGroup::motion2),
}};

#undef CL_MOTION

namespace detail {
constexpr ParamSpec hit(ParamSpec s, float mutate) {
    s.timing = ModTiming::hit;
    s.mutate = mutate;
    return s;
}
constexpr ParamSpec unfeatured(ParamSpec s) {
    s.featured = false;
    return s;
}
constexpr ParamSpec noted(ParamSpec s) {
    s.note = true;
    return s;
}
using VoiceText = std::array<std::string_view, kit::kFieldCount>;
// One lane's voice: its engine, then what the engine plays with, each read when the lane is struck. Pitch, Decay and
// Level are the featured controls.
constexpr std::array<ParamSpec, kit::kFieldCount> voiceRows(int lane, const VoiceText& keys, const VoiceText& names) {
    const kit::Voice& d = kit::kDefaultKit[static_cast<std::size_t>(lane)];
    const ParamGroup g = voiceGroup(lane);
    const auto f = [](double v) { return static_cast<float>(v); };
    return {{
        choice(keys[0], names[0], choices::voiceEngine, static_cast<int>(d.engine), g, false),
        hit(noted(logarithmic(ranged(keys[1], names[1], f(kit::kPitchMinHz), f(kit::kPitchMaxHz), f(d.pitchHz),
                                     Unit::hz, g, ModScale::octaves, 2.0f))),
            0.05f),
        hit(logarithmic(ranged(keys[2], names[2], f(kit::kDecayMinMs), f(kit::kDecayMaxMs), f(d.decayMs), Unit::ms, g,
                               ModScale::octaves, 2.0f)),
            0.12f),
        hit(ranged(keys[3], names[3], f(kit::kLevelMinDb), f(kit::kLevelMaxDb), f(d.levelDb), Unit::dB, g,
                   ModScale::linear, 24.0f),
            0.0f),
        hit(unfeatured(amount(keys[4], names[4], f(d.character), g)), 0.2f),
        hit(unfeatured(amount(keys[5], names[5], f(d.toneA), g)), 0.2f),
        hit(unfeatured(amount(keys[6], names[6], f(d.toneB), g)), 0.2f),
        hit(unfeatured(ranged(keys[7], names[7], f(kit::kSweepMinSt), f(kit::kSweepMaxSt), f(d.sweepSt),
                              Unit::semitones, g, ModScale::linear, 48.0f)),
            0.1f),
        hit(unfeatured(logarithmic(ranged(keys[8], names[8], f(kit::kSweepTimeMinMs), f(kit::kSweepTimeMaxMs),
                                          f(d.sweepMs), Unit::ms, g, ModScale::octaves, 2.0f))),
            0.1f),
        hit(unfeatured(ranged(keys[9], names[9], -1.0f, 1.0f, f(d.pan), Unit::percent, g, ModScale::linear, 1.0f)),
            0.1f),
        toggle(keys[10], names[10], d.filter, g, false),
    }};
}
} // namespace detail

#define CL_VOICE(n, Name)                                                                                              \
    detail::voiceRows(n - 1,                                                                                           \
                      {"voice" #n "Engine", "voice" #n "Pitch", "voice" #n "Decay", "voice" #n "Level",                \
                       "voice" #n "Character", "voice" #n "ToneA", "voice" #n "ToneB", "voice" #n "Sweep",             \
                       "voice" #n "SweepTime", "voice" #n "Pan", "voice" #n "Filter"},                                 \
                      {Name " engine", Name " pitch", Name " decay", Name " level", Name " character", Name " tone A", \
                       Name " tone B", Name " sweep", Name " sweep time", Name " pan", Name " filter"})

// The bus: the filter the voices with Filter on pass through, then Drive, Glue and Pump on the whole kit, then the
// two shelves.
inline constexpr std::array<ParamSpec, 10> kBusRows{{
    detail::choice("busFilter", "Filter type", choices::busFilter, 0, ParamGroup::bus, false),
    detail::logarithmic(detail::ranged("busCutoff", "Cutoff", 20.0f, 20000.0f, 20000.0f, Unit::hz, ParamGroup::bus,
                                       ModScale::octaves, 5.0f)),
    detail::amount("busResonance", "Resonance", 0.0f, ParamGroup::bus),
    detail::amount("busDrive", "Drive", 0.0f, ParamGroup::bus),
    detail::unfeatured(detail::amount("busGlue", "Glue", 0.2f, ParamGroup::bus)),
    detail::amount("busPump", "Pump", 0.0f, ParamGroup::bus),
    detail::unfeatured(detail::logarithmic(detail::ranged("eqLowHz", "Low freq", 30.0f, 400.0f, 90.0f, Unit::hz,
                                                          ParamGroup::bus, ModScale::octaves, 2.0f))),
    detail::unfeatured(
        detail::ranged("eqLowDb", "Low gain", -12.0f, 12.0f, 0.0f, Unit::dB, ParamGroup::bus, ModScale::linear, 12.0f)),
    detail::unfeatured(detail::logarithmic(detail::ranged("eqHighHz", "High freq", 2000.0f, 16000.0f, 8000.0f, Unit::hz,
                                                          ParamGroup::bus, ModScale::octaves, 2.0f))),
    detail::unfeatured(detail::ranged("eqHighDb", "High gain", -12.0f, 12.0f, 0.0f, Unit::dB, ParamGroup::bus,
                                      ModScale::linear, 12.0f)),
}};

// What a note played into Cutline does in Drums mode (Pad MIDI's C4 to F4 excepted): nothing; strike the lane whose
// note it is; or play the Keys lane pitched by the key, varied by the key, rolled at the key's rate, or flammed at the
// key's spacing (cl/keys.h).
inline constexpr std::array<ParamSpec, 2> kKeysRows{{
    detail::choice("keysMode", "Keys", choices::keysMode, 1, ParamGroup::pad, false),
    detail::choice("keysLane", "Keys lane", choices::keysLane, 0, ParamGroup::pad, false),
}};

// Where each lane's drum plays: Main (through the shared bus) or its own dry stereo output bus.
inline constexpr std::array<ParamSpec, kit::kVoiceCount> kOutputRows{{
    detail::hinted(2, detail::choice("voice1Output", "Kick output", choices::voiceOutput, 0, voiceGroup(0), false)),
    detail::hinted(2, detail::choice("voice2Output", "Snare output", choices::voiceOutput, 0, voiceGroup(1), false)),
    detail::hinted(2, detail::choice("voice3Output", "Ghost output", choices::voiceOutput, 0, voiceGroup(2), false)),
    detail::hinted(2, detail::choice("voice4Output", "Clap output", choices::voiceOutput, 0, voiceGroup(3), false)),
    detail::hinted(2,
                   detail::choice("voice5Output", "Closed hat output", choices::voiceOutput, 0, voiceGroup(4), false)),
    detail::hinted(2, detail::choice("voice6Output", "Open hat output", choices::voiceOutput, 0, voiceGroup(5), false)),
    detail::hinted(2, detail::choice("voice7Output", "Perc A output", choices::voiceOutput, 0, voiceGroup(6), false)),
    detail::hinted(2, detail::choice("voice8Output", "Perc B output", choices::voiceOutput, 0, voiceGroup(7), false)),
}};

inline constexpr auto kParams = hba::core::hostTable(
    hba::core::joinRows(kBaseRows, CL_VOICE(1, "Kick"), CL_VOICE(2, "Snare"), CL_VOICE(3, "Ghost"), CL_VOICE(4, "Clap"),
                        CL_VOICE(5, "Closed hat"), CL_VOICE(6, "Open hat"), CL_VOICE(7, "Perc A"),
                        CL_VOICE(8, "Perc B"), kBusRows, kKeysRows, kOutputRows),
    {"noteMap", "padTouch", "padHold", "audition"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);

#undef CL_VOICE

constexpr const ParamSpec& spec(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }

namespace detail {
struct KeyAt {
    ParamId id;
    std::string_view key;
};
#define CL_KEY_AT(name)                                                                                                \
    KeyAt { ParamId::name, #name }
// Every ParamId with its key, in enum order: row i of kParams is the i-th name here.
inline constexpr std::array<KeyAt, kParamCount> kKeysInEnumOrder{{CL_KEY_AT(macro1),
                                                                  CL_KEY_AT(macro2),
                                                                  CL_KEY_AT(macro3),
                                                                  CL_KEY_AT(macro4),
                                                                  CL_KEY_AT(macro5),
                                                                  CL_KEY_AT(macro6),
                                                                  CL_KEY_AT(macro7),
                                                                  CL_KEY_AT(macro8),
                                                                  CL_KEY_AT(density),
                                                                  CL_KEY_AT(swing),
                                                                  CL_KEY_AT(dynamics),
                                                                  CL_KEY_AT(velocity),
                                                                  CL_KEY_AT(gateLen),
                                                                  CL_KEY_AT(shiftMs),
                                                                  CL_KEY_AT(fillEvery),
                                                                  CL_KEY_AT(fillNow),
                                                                  CL_KEY_AT(scene),
                                                                  CL_KEY_AT(seqRate),
                                                                  CL_KEY_AT(sceneQuantize),
                                                                  CL_KEY_AT(engineMode),
                                                                  CL_KEY_AT(noteMap),
                                                                  CL_KEY_AT(slicerStyle),
                                                                  CL_KEY_AT(strumMs),
                                                                  CL_KEY_AT(slicerLatch),
                                                                  CL_KEY_AT(padProgram),
                                                                  CL_KEY_AT(padX),
                                                                  CL_KEY_AT(padY),
                                                                  CL_KEY_AT(padTouch),
                                                                  CL_KEY_AT(padHold),
                                                                  CL_KEY_AT(padMidi),
                                                                  CL_KEY_AT(padCcMode),
                                                                  CL_KEY_AT(ccThinMs),
                                                                  CL_KEY_AT(audition),
                                                                  CL_KEY_AT(auditionGain),
                                                                  CL_KEY_AT(motion1Speed),
                                                                  CL_KEY_AT(motion1Phase),
                                                                  CL_KEY_AT(motion1Swing),
                                                                  CL_KEY_AT(motion1Depth),
                                                                  CL_KEY_AT(motion1Shape),
                                                                  CL_KEY_AT(motion1Length),
                                                                  CL_KEY_AT(motion1Feel),
                                                                  CL_KEY_AT(motion1Send),
                                                                  CL_KEY_AT(motion2Speed),
                                                                  CL_KEY_AT(motion2Phase),
                                                                  CL_KEY_AT(motion2Swing),
                                                                  CL_KEY_AT(motion2Depth),
                                                                  CL_KEY_AT(motion2Shape),
                                                                  CL_KEY_AT(motion2Length),
                                                                  CL_KEY_AT(motion2Feel),
                                                                  CL_KEY_AT(motion2Send),
                                                                  CL_KEY_AT(voice1Engine),
                                                                  CL_KEY_AT(voice1Pitch),
                                                                  CL_KEY_AT(voice1Decay),
                                                                  CL_KEY_AT(voice1Level),
                                                                  CL_KEY_AT(voice1Character),
                                                                  CL_KEY_AT(voice1ToneA),
                                                                  CL_KEY_AT(voice1ToneB),
                                                                  CL_KEY_AT(voice1Sweep),
                                                                  CL_KEY_AT(voice1SweepTime),
                                                                  CL_KEY_AT(voice1Pan),
                                                                  CL_KEY_AT(voice1Filter),
                                                                  CL_KEY_AT(voice2Engine),
                                                                  CL_KEY_AT(voice2Pitch),
                                                                  CL_KEY_AT(voice2Decay),
                                                                  CL_KEY_AT(voice2Level),
                                                                  CL_KEY_AT(voice2Character),
                                                                  CL_KEY_AT(voice2ToneA),
                                                                  CL_KEY_AT(voice2ToneB),
                                                                  CL_KEY_AT(voice2Sweep),
                                                                  CL_KEY_AT(voice2SweepTime),
                                                                  CL_KEY_AT(voice2Pan),
                                                                  CL_KEY_AT(voice2Filter),
                                                                  CL_KEY_AT(voice3Engine),
                                                                  CL_KEY_AT(voice3Pitch),
                                                                  CL_KEY_AT(voice3Decay),
                                                                  CL_KEY_AT(voice3Level),
                                                                  CL_KEY_AT(voice3Character),
                                                                  CL_KEY_AT(voice3ToneA),
                                                                  CL_KEY_AT(voice3ToneB),
                                                                  CL_KEY_AT(voice3Sweep),
                                                                  CL_KEY_AT(voice3SweepTime),
                                                                  CL_KEY_AT(voice3Pan),
                                                                  CL_KEY_AT(voice3Filter),
                                                                  CL_KEY_AT(voice4Engine),
                                                                  CL_KEY_AT(voice4Pitch),
                                                                  CL_KEY_AT(voice4Decay),
                                                                  CL_KEY_AT(voice4Level),
                                                                  CL_KEY_AT(voice4Character),
                                                                  CL_KEY_AT(voice4ToneA),
                                                                  CL_KEY_AT(voice4ToneB),
                                                                  CL_KEY_AT(voice4Sweep),
                                                                  CL_KEY_AT(voice4SweepTime),
                                                                  CL_KEY_AT(voice4Pan),
                                                                  CL_KEY_AT(voice4Filter),
                                                                  CL_KEY_AT(voice5Engine),
                                                                  CL_KEY_AT(voice5Pitch),
                                                                  CL_KEY_AT(voice5Decay),
                                                                  CL_KEY_AT(voice5Level),
                                                                  CL_KEY_AT(voice5Character),
                                                                  CL_KEY_AT(voice5ToneA),
                                                                  CL_KEY_AT(voice5ToneB),
                                                                  CL_KEY_AT(voice5Sweep),
                                                                  CL_KEY_AT(voice5SweepTime),
                                                                  CL_KEY_AT(voice5Pan),
                                                                  CL_KEY_AT(voice5Filter),
                                                                  CL_KEY_AT(voice6Engine),
                                                                  CL_KEY_AT(voice6Pitch),
                                                                  CL_KEY_AT(voice6Decay),
                                                                  CL_KEY_AT(voice6Level),
                                                                  CL_KEY_AT(voice6Character),
                                                                  CL_KEY_AT(voice6ToneA),
                                                                  CL_KEY_AT(voice6ToneB),
                                                                  CL_KEY_AT(voice6Sweep),
                                                                  CL_KEY_AT(voice6SweepTime),
                                                                  CL_KEY_AT(voice6Pan),
                                                                  CL_KEY_AT(voice6Filter),
                                                                  CL_KEY_AT(voice7Engine),
                                                                  CL_KEY_AT(voice7Pitch),
                                                                  CL_KEY_AT(voice7Decay),
                                                                  CL_KEY_AT(voice7Level),
                                                                  CL_KEY_AT(voice7Character),
                                                                  CL_KEY_AT(voice7ToneA),
                                                                  CL_KEY_AT(voice7ToneB),
                                                                  CL_KEY_AT(voice7Sweep),
                                                                  CL_KEY_AT(voice7SweepTime),
                                                                  CL_KEY_AT(voice7Pan),
                                                                  CL_KEY_AT(voice7Filter),
                                                                  CL_KEY_AT(voice8Engine),
                                                                  CL_KEY_AT(voice8Pitch),
                                                                  CL_KEY_AT(voice8Decay),
                                                                  CL_KEY_AT(voice8Level),
                                                                  CL_KEY_AT(voice8Character),
                                                                  CL_KEY_AT(voice8ToneA),
                                                                  CL_KEY_AT(voice8ToneB),
                                                                  CL_KEY_AT(voice8Sweep),
                                                                  CL_KEY_AT(voice8SweepTime),
                                                                  CL_KEY_AT(voice8Pan),
                                                                  CL_KEY_AT(voice8Filter),
                                                                  CL_KEY_AT(busFilter),
                                                                  CL_KEY_AT(busCutoff),
                                                                  CL_KEY_AT(busResonance),
                                                                  CL_KEY_AT(busDrive),
                                                                  CL_KEY_AT(busGlue),
                                                                  CL_KEY_AT(busPump),
                                                                  CL_KEY_AT(eqLowHz),
                                                                  CL_KEY_AT(eqLowDb),
                                                                  CL_KEY_AT(eqHighHz),
                                                                  CL_KEY_AT(eqHighDb),
                                                                  CL_KEY_AT(keysMode),
                                                                  CL_KEY_AT(keysLane),
                                                                  CL_KEY_AT(voice1Output),
                                                                  CL_KEY_AT(voice2Output),
                                                                  CL_KEY_AT(voice3Output),
                                                                  CL_KEY_AT(voice4Output),
                                                                  CL_KEY_AT(voice5Output),
                                                                  CL_KEY_AT(voice6Output),
                                                                  CL_KEY_AT(voice7Output),
                                                                  CL_KEY_AT(voice8Output)}};
#undef CL_KEY_AT

constexpr bool tableFollowsParamId() noexcept {
    for (std::size_t i = 0; i < kKeysInEnumOrder.size(); ++i)
        if (static_cast<std::size_t>(kKeysInEnumOrder[i].id) != i || kParams[i].key != kKeysInEnumOrder[i].key)
            return false;
    return true;
}
} // namespace detail

static_assert(detail::tableFollowsParamId(),
              "kParams has one row per ParamId, in ParamId order. After adding, removing or moving a ParamId, put its "
              "kParams row and its kKeysInEnumOrder entry (above) at the same position.");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7 &&
                  spec(macroParam(3)).key == "macro4",
              "the eight macros are the first eight parameters");
static_assert(spec(motionParam(1, MotionField::send)).key == "motion2Send" &&
                  spec(motionParam(0, MotionField::speed)).key == "motion1Speed" &&
                  motionOf(ParamId::motion2Feel) == 1 && motionOf(ParamId::auditionGain) == -1,
              "the Motion parameters run in MotionField order");
static_assert(spec(voiceParam(0, kit::Field::engine)).key == "voice1Engine" &&
                  spec(voiceParam(7, kit::Field::filter)).key == "voice8Filter" &&
                  spec(voiceParam(3, kit::Field::sweepTime)).key == "voice4SweepTime" &&
                  voiceOf(ParamId::voice8Filter) == 7 && voiceOf(ParamId::busFilter) == -1 &&
                  voiceOf(ParamId::motion2Send) == -1 && fieldOf(ParamId::voice5Decay) == kit::Field::decay,
              "each voice's parameters run in kit::Field order, lane by lane");
static_assert(spec(voiceOutputParam(0)).key == "voice1Output" && spec(voiceOutputParam(7)).key == "voice8Output",
              "each lane's output routing parameter runs in lane order");

// The number of featured controls.
constexpr int featuredCount() noexcept {
    int n = 0;
    for (const auto& s : kParams)
        n += s.featured ? 1 : 0;
    return n;
}

// Live-performance gestures (the PLAY pad's X/Y, touch and Hold, and Fill now) are played, not edited: Undo and
// A/B neither record them as steps nor restore them (an Undo must never re-engage Hold), and presets leave them out.
constexpr bool isPerformanceParam(ParamId id) noexcept {
    return id == ParamId::padX || id == ParamId::padY || id == ParamId::padTouch || id == ParamId::padHold ||
           id == ParamId::fillNow;
}

// What a preset saves and loads. The performer's gestures and each lane's output bus stay the session's: a preset that
// moved a lane to another bus would undo the mixer set up in the host.
constexpr bool presetCarries(ParamId id) noexcept {
    return !isPerformanceParam(id) && (id < voiceOutputParam(0) || id > voiceOutputParam(kit::kVoiceCount - 1));
}

struct Params {
    std::array<float, kParamCount> values{};

    constexpr Params() noexcept {
        for (std::size_t i = 0; i < kParams.size(); ++i)
            values[i] = kParams[i].def;
    }

    constexpr float operator[](ParamId id) const noexcept { return values[static_cast<std::size_t>(id)]; }
    constexpr float& operator[](ParamId id) noexcept { return values[static_cast<std::size_t>(id)]; }

    bool operator==(const Params&) const noexcept = default;

    constexpr bool on(ParamId id) const noexcept { return (*this)[id] >= 0.5f; }
    constexpr int choice(ParamId id) const noexcept { return static_cast<int>((*this)[id] + 0.5f); }
};

// A lane's voice as `p` sets it.
constexpr kit::Voice readVoice(const Params& p, int lane) noexcept {
    const auto at = [&p, lane](kit::Field f) { return static_cast<double>(p[voiceParam(lane, f)]); };
    kit::Voice v;
    v.engine =
        static_cast<kit::Engine>(std::clamp(p.choice(voiceParam(lane, kit::Field::engine)), 0, kit::kEngineCount - 1));
    v.pitchHz = at(kit::Field::pitch);
    v.decayMs = at(kit::Field::decay);
    v.levelDb = at(kit::Field::level);
    v.character = at(kit::Field::character);
    v.toneA = at(kit::Field::toneA);
    v.toneB = at(kit::Field::toneB);
    v.sweepSt = at(kit::Field::sweep);
    v.sweepMs = at(kit::Field::sweepTime);
    v.pan = at(kit::Field::pan);
    v.filter = p.on(voiceParam(lane, kit::Field::filter));
    return v;
}

// Writes a voice into `p`, each value held to its parameter's range.
void writeVoice(Params& p, int lane, const kit::Voice& v);

std::optional<ParamId> findParam(std::string_view key);
float clampValue(const ParamSpec& spec, float real);
float toNormalised(const ParamSpec& spec, float real);
float fromNormalised(const ParamSpec& spec, float normalised);
// The text a control and the host show ("62%", "-4.0 ms", "×1.5", "1/16"), and what typing accepts back.
std::string formatValue(const ParamSpec& spec, float real);
std::optional<float> parseValue(const ParamSpec& spec, std::string_view text);
inline std::string formatValue(ParamId id, float real) { return formatValue(spec(id), real); }
inline std::optional<float> parseValue(ParamId id, std::string_view text) { return parseValue(spec(id), text); }

} // namespace cl
