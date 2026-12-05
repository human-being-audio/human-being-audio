// SPDX-License-Identifier: AGPL-3.0-or-later
// Single source of truth for Cutline's parameter contract. Order is the automation contract: the eight macros come
// first (the bank Ableton Live and Push show first), then the groove, the scene and the MIDI Slicer, the PLAY pad,
// and the two Motion modulators.
#pragma once

#include <hba/core/modulation.h>
#include <hba/core/value_text.h>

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

    count
};

inline constexpr int kParamCount = static_cast<int>(ParamId::count);
static_assert(kParamCount <= 64, "Cutline stays within Ableton Live's 64-parameter limit");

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

// Where a Motion modulator sends its value besides its routes: nowhere, a MIDI CC, channel pressure or pitch bend.
enum class MotionSend : std::uint8_t { off = 0, cc74 = 1, cc1 = 2, cc11 = 3, cc71 = 4, pressure = 5, pitchBend = 6 };
inline constexpr int kMotionSendCount = 7;

enum class EngineMode : std::uint8_t { drum = 0, slicer = 1 };
enum class NoteMap : std::uint8_t {
    liveRack = 0,
    strikeBody = 1,
    chromatic = 2,
    addictiveDrums = 3,
    toontrack = 4,
    bfd3 = 5,
    ggd = 6,
    ssd5 = 7,
    kontakt = 8,
    xlnXo = 9,
};
inline constexpr int kNoteMapCount = 10;
enum class SlicerStyle : std::uint8_t { stabChop = 0, strumFlam = 1, breakArp = 2, bassStab = 3, clipSlice = 4 };
enum class SeqRate : std::uint8_t { half = 0, normal = 1, doubleTime = 2 };
enum class Quantize : std::uint8_t { instant = 0, sixteenth = 1, quarter = 2, oneBar = 3 };
enum class PadProgram : std::uint8_t { repeat = 0, roll = 1, density = 2, rate = 3, drop = 4, fill = 5 };
enum class PadCcMode : std::uint8_t { off = 0, cc74AndCc1 = 1, cc74AndVel = 2, cc1AndAt = 3 };

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

// The sections of the destination menus.
enum class ParamGroup : std::uint8_t { macros, groove, slicer, pad, sound, motion1, motion2 };
inline constexpr std::array<std::string_view, 7> kParamGroupNames{"Macros", "Groove",   "MIDI Slicer", "PLAY",
                                                                  "Sound",  "Motion 1", "Motion 2"};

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
    bool automatable = true;
    // Modulation (hba/core/modulation.h): how routes move it (none keeps it out of reach; choices and toggles never
    // are), how far a full-depth route reaches in its own units (or octaves, or degrees), and when the engine reads
    // it: every block, at its start.
    ModScale mod = ModScale::none;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    ParamGroup group = ParamGroup::groove;

    // How its value reads as text (hba/core/value_text.h): bipolar ranges carry a sign.
    constexpr hba::core::ValueStyle style() const { return {unit, min < 0.0f, false}; }
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 5> fillEvery{"Off", "2 bars", "4 bars", "8 bars", "16 bars"};
inline constexpr std::array<std::string_view, 2> engineMode{"Drums", "MIDI Slicer"};
inline constexpr std::array<std::string_view, kNoteMapCount> noteMap{
    "Live Rack / GM", "Strike Body",   "Chromatic",  "Addictive Drums 2", "Toontrack (SD3/EZD)",
    "BFD3",           "GetGood Drums", "Slate SSD5", "NI Studio / Abbey", "XLN XO"};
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
                           bool automatable = true) {
    return {.key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = choices::offOn,
            .automatable = automatable,
            .group = group};
}
constexpr ParamSpec choice(std::string_view key, std::string_view name, std::span<const std::string_view> list, int def,
                           ParamGroup group, bool automatable = true) {
    return {.key = key,
            .name = name,
            .kind = ParamKind::choice,
            .max = static_cast<float>(list.size() - 1),
            .def = static_cast<float>(def),
            .choices = list,
            .automatable = automatable,
            .group = group};
}
constexpr ParamSpec macro(std::string_view key, std::string_view name) {
    return {.key = key, .name = name, .unit = Unit::percent, .group = ParamGroup::macros};
}
constexpr ParamSpec unrouted(ParamSpec s) {
    s.mod = ModScale::none;
    return s;
}
constexpr ParamSpec setup(ParamSpec s) {
    s.automatable = false;
    return s;
}
constexpr ParamSpec logarithmic(ParamSpec s) {
    s.skew = 0.0f;
    return s;
}
} // namespace detail

#define CL_MOTION(n, group)                                                                                            \
    detail::logarithmic(detail::ranged("motion" #n "Speed", "Motion " #n " speed", 0.25f, 4.0f, 1.0f, Unit::ratio,     \
                                       group, ModScale::octaves, 2.0f)),                                               \
        detail::ranged("motion" #n "Phase", "Motion " #n " phase", 0.0f, 360.0f, 0.0f, Unit::degrees, group,           \
                       ModScale::wrap, 180.0f),                                                                        \
        detail::ranged("motion" #n "Swing", "Motion " #n " swing", 0.5f, 0.75f, 0.5f, Unit::percent, group,            \
                       ModScale::linear, 0.25f),                                                                       \
        detail::ranged("motion" #n "Depth", "Motion " #n " depth", -1.0f, 1.0f, 1.0f, Unit::percent, group,            \
                       ModScale::linear, 1.0f),                                                                        \
        detail::choice("motion" #n "Shape", "Motion " #n " shape", choices::motionShape, 0, group, false),             \
        detail::choice("motion" #n "Length", "Motion " #n " length", choices::motionLength, kMotionDefaultLength,      \
                       group, false),                                                                                  \
        detail::choice("motion" #n "Feel", "Motion " #n " feel", choices::motionFeel, 0, group, false),                \
        detail::choice("motion" #n "Send", "Motion " #n " send", choices::motionSend, 0, group, false)

inline constexpr std::array<ParamSpec, kParamCount> kParams{{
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

constexpr const ParamSpec& spec(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }

namespace detail {
struct KeyAt {
    ParamId id;
    std::string_view key;
};
#define CL_KEY_AT(name)                                                                                                \
    KeyAt { ParamId::name, #name }
// Every ParamId with its key, in enum order: row i of kParams is the i-th name here.
inline constexpr std::array<KeyAt, kParamCount> kKeysInEnumOrder{
    CL_KEY_AT(macro1),       CL_KEY_AT(macro2),       CL_KEY_AT(macro3),        CL_KEY_AT(macro4),
    CL_KEY_AT(macro5),       CL_KEY_AT(macro6),       CL_KEY_AT(macro7),        CL_KEY_AT(macro8),
    CL_KEY_AT(density),      CL_KEY_AT(swing),        CL_KEY_AT(dynamics),      CL_KEY_AT(velocity),
    CL_KEY_AT(gateLen),      CL_KEY_AT(shiftMs),      CL_KEY_AT(fillEvery),     CL_KEY_AT(fillNow),
    CL_KEY_AT(scene),        CL_KEY_AT(seqRate),      CL_KEY_AT(sceneQuantize), CL_KEY_AT(engineMode),
    CL_KEY_AT(noteMap),      CL_KEY_AT(slicerStyle),  CL_KEY_AT(strumMs),       CL_KEY_AT(slicerLatch),
    CL_KEY_AT(padProgram),   CL_KEY_AT(padX),         CL_KEY_AT(padY),          CL_KEY_AT(padTouch),
    CL_KEY_AT(padHold),      CL_KEY_AT(padMidi),      CL_KEY_AT(padCcMode),     CL_KEY_AT(ccThinMs),
    CL_KEY_AT(audition),     CL_KEY_AT(auditionGain), CL_KEY_AT(motion1Speed),  CL_KEY_AT(motion1Phase),
    CL_KEY_AT(motion1Swing), CL_KEY_AT(motion1Depth), CL_KEY_AT(motion1Shape),  CL_KEY_AT(motion1Length),
    CL_KEY_AT(motion1Feel),  CL_KEY_AT(motion1Send),  CL_KEY_AT(motion2Speed),  CL_KEY_AT(motion2Phase),
    CL_KEY_AT(motion2Swing), CL_KEY_AT(motion2Depth), CL_KEY_AT(motion2Shape),  CL_KEY_AT(motion2Length),
    CL_KEY_AT(motion2Feel),  CL_KEY_AT(motion2Send)};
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

// How many parameters the host may automate: Live shows an empty device panel past 64.
constexpr int automatableCount() noexcept {
    int n = 0;
    for (const auto& s : kParams)
        n += s.automatable ? 1 : 0;
    return n;
}
static_assert(automatableCount() <= 64);

// Live-performance gestures (the PLAY pad's X/Y, touch and Hold, and Fill now) are played, not edited: Undo and
// A/B neither record them as steps nor restore them (an Undo must never re-engage Hold), and presets neither save
// nor load them.
constexpr bool isPerformanceParam(ParamId id) noexcept {
    return id == ParamId::padX || id == ParamId::padY || id == ParamId::padTouch || id == ParamId::padHold ||
           id == ParamId::fillNow;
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
    constexpr int integer(ParamId id) const noexcept { return static_cast<int>((*this)[id] + 0.5f); }
};

std::optional<ParamId> findParam(std::string_view key);
float clampToRange(const ParamSpec& spec, float real);
float toNormalised(const ParamSpec& spec, float real);
float fromNormalised(const ParamSpec& spec, float normalised);
// The text a control and the host show ("62%", "-4.0 ms", "×1.5", "1/16"), and what typing accepts back.
std::string formatValue(const ParamSpec& spec, float real);
std::optional<float> parseValue(const ParamSpec& spec, std::string_view text);
inline std::string formatValue(ParamId id, float real) { return formatValue(spec(id), real); }
inline std::optional<float> parseValue(ParamId id, std::string_view text) { return parseValue(spec(id), text); }

} // namespace cl
