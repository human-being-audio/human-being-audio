// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Resolvent's parameter table: the one source of truth for the engine, the host's parameters, the editor, the
// modulation destinations and the preset JSON. Host parameters 0..7 are Macro 1..8; the featured parameters
// come first, in six banks of eight (48 <= Live's 64).
#pragma once

#include <hba/core/automation.h>

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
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

namespace cn {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kFeaturedCount = 48;

using hba::core::ModScale;
using hba::core::Unit;
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Section : std::uint8_t { macros, glide, target, stack, echo, output, motion };

enum class Target : std::uint8_t { notes = 0, harmonics = 1, sidechain = 2 };
enum class AuditionLoop : std::uint8_t { off = 0, bass = 1, breakbeat = 2, pad = 3, arp = 4 };

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 3> target{"Notes", "Harmonics", "Sidechain"};
inline constexpr std::array<std::string_view, 12> root{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
// The named sets, then Custom: the notes the player drew (Custom Notes).
inline constexpr std::array<std::string_view, 23> notes{
    "Octaves",    "Fifths",     "Major",      "Minor",       "Sus2",        "Sus4",      "Maj7",     "Min7",
    "Dom7",       "Min9",       "Maj9",       "Major Scale", "Minor Scale", "Dorian",    "Phrygian", "Lydian",
    "Mixolydian", "Pent Major", "Pent Minor", "Harm Minor",  "Whole Tone",  "Chromatic", "Custom"};
inline constexpr int kCustomNotes = static_cast<int>(notes.size()) - 1;
inline constexpr std::array<std::string_view, 5> octave{"1", "2", "3", "4", "5"};
inline constexpr std::array<std::string_view, 10> echoTime{"1/16", "1/16.", "1/8T", "1/8", "1/8.",
                                                           "1/4T", "1/4",   "1/4.", "1/2", "1 Bar"};
inline constexpr std::array<double, 10> echoQuarters{0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0};
inline constexpr std::array<std::string_view, 5> audition{"Off", "Bass", "Break", "Pad", "Arp"};
inline constexpr std::array<std::string_view, 6> voicing{"Triad", "Open", "Seventh", "Octaves", "Sus", "Wide"};
inline constexpr std::array<std::string_view, 3> stackRegister{"-1 Oct", "0", "+1 Oct"};

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{"Sine",  "Triangle", "Ramp Up", "Ramp Down", "Square",
                                                          "Steps", "Custom",   "Drift",   "ADSR"};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

enum class ParamId : std::uint8_t {
    // Bank 0 (0..7): Macros
    macro1 = 0,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // Bank 1 (8..15): Glide, how the partials move
    morph,
    glide,
    reach,
    focus,
    shift,
    stretch,
    formant,
    detune,

    // Bank 2 (16..23): Target, where they move to
    target,
    root,
    notes,
    octave,
    odd,
    follow,
    hold,
    texture,

    // Bank 3 (24..31): Stack, every partial also sung at the chord's other tones
    stack,
    voicing,
    stackRegister,
    spread,
    bloom,
    strum,
    drift,
    shade,

    // Bank 4 (32..39): Echo, repeats that keep moving
    echo,
    echoTime,
    feedback,
    resolve,
    climb,
    echoTilt,
    pingPong,
    duck,

    // Bank 5 (40..47): Output
    guard,
    guardHz,
    tilt,
    width,
    mix,
    outputGain,
    limit,
    ceiling,

    // Setup (outside the initial banks, >= 48)
    motion,
    audition,
    customNotes,

    // Motion modulators, kModStride contiguous parameters each in ModField order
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
    mod1Speed,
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
    mod2Speed,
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
    mod3Speed,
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
    mod4Speed,
    mod4Swing,

    count
};

inline constexpr int kParamCount = static_cast<int>(ParamId::count);
inline constexpr int kModStride = 14;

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
    swing,
};

static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7);
static_assert(static_cast<int>(ParamId::morph) == 8 && static_cast<int>(ParamId::target) == 16 &&
                  static_cast<int>(ParamId::stack) == 24 && static_cast<int>(ParamId::echo) == 32 &&
                  static_cast<int>(ParamId::guard) == 40 && static_cast<int>(ParamId::motion) == kFeaturedCount,
              "Featured parameters sit in banks of eight: move whole banks, not single parameters");
static_assert(static_cast<int>(ParamId::count) - static_cast<int>(ParamId::mod1On) == kModCount * kModStride &&
                  static_cast<int>(ModField::swing) + 1 == kModStride,
              "Each modulator is kModStride contiguous parameters in ModField order, and the four end the table");

constexpr ParamId macroParam(int index) noexcept { return static_cast<ParamId>(std::clamp(index, 0, kMacroCount - 1)); }

constexpr ParamId modParam(int mod, ModField field) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + std::clamp(mod, 0, kModCount - 1) * kModStride +
                                static_cast<int>(field));
}

constexpr bool isModSpeed(ParamId id) noexcept {
    const int i = static_cast<int>(id) - static_cast<int>(ParamId::mod1On);
    return i >= 0 && i % kModStride == static_cast<int>(ModField::speed);
}

struct ParamSpec {
    ParamId id{};
    std::string_view key;
    std::string_view name;
    Section section{};
    ParamKind kind{};
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    float skew = 1.0f; // 0 = logarithmic
    Unit unit = Unit::none;
    std::span<const std::string_view> choices{};
    bool featured = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    // How far a Mutate may move it at full amount, a share of its travel (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;
    bool automatable = true;
};

constexpr ParamSpec makeCont(ParamId id, std::string_view key, std::string_view name, Section sec, float min, float max,
                             float def, Unit unit = Unit::none, float skew = 1.0f, bool featured = true,
                             ModScale mod = ModScale::automatic, float modReach = 0.0f) {
    return {id, key, name, sec, ParamKind::continuous, min, max, def, skew, unit, {}, featured, mod, modReach};
}

constexpr ParamSpec makeChoice(ParamId id, std::string_view key, std::string_view name, Section sec,
                               std::span<const std::string_view> ch, int def, bool featured = true) {
    return {id,
            key,
            name,
            sec,
            ParamKind::choice,
            0.0f,
            static_cast<float>(ch.size() - 1),
            static_cast<float>(def),
            1.0f,
            Unit::none,
            ch,
            featured,
            ModScale::none};
}

constexpr ParamSpec makeToggle(ParamId id, std::string_view key, std::string_view name, Section sec, bool def,
                               bool featured = true) {
    return {id,   key,        name,           sec,      ParamKind::toggle, 0.0f, 1.0f, def ? 1.0f : 0.0f,
            1.0f, Unit::none, choices::offOn, featured, ModScale::none};
}

constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}

namespace detail {
inline constexpr hba::core::LaneDesign kLaneDesign{.words = hba::core::kLaneKeySuffixes};
inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>(kLaneDesign);
// Every lane field in LaneField's order, Speed among them: Resolvent keeps a lane's Speed with its lane, off the
// host's list, so the five banks of eight stay whole.
inline constexpr std::array<hba::core::LaneField, kModStride> kLaneOrder{
    hba::core::LaneField::on,      hba::core::LaneField::rate,  hba::core::LaneField::phase,
    hba::core::LaneField::depth,   hba::core::LaneField::shape, hba::core::LaneField::follow,
    hba::core::LaneField::ratio,   hba::core::LaneField::mode,  hba::core::LaneField::hz,
    hba::core::LaneField::sustain, hba::core::LaneField::loop,  hba::core::LaneField::feel,
    hba::core::LaneField::speed,   hba::core::LaneField::swing};

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    ParamSpec s{.id = modParam(row.lane, hba::core::laneField<ModField>(row.field)),
                .key = row.key,
                .name = row.name,
                .section = Section::motion,
                .min = row.min,
                .max = row.max,
                .def = row.def,
                .featured = false,
                .mod = ModScale::none};
    const auto discrete = [&s](ParamKind kind, std::span<const std::string_view> labels) {
        s.kind = kind;
        s.max = static_cast<float>(labels.size() - 1);
        s.choices = labels;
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
        s.mod = ModScale::wrap;
        break;
    case F::depth:
        s.unit = Unit::percent;
        s.mod = ModScale::automatic;
        break;
    case F::hz:
        s.unit = Unit::hz;
        s.skew = 0.0f;
        s.mod = ModScale::automatic;
        break;
    case F::speed:
        s.unit = Unit::ratio;
        s.skew = 0.0f;
        s.mod = ModScale::automatic;
        break;
    case F::sustain:
        s.unit = Unit::percent;
        s.mod = ModScale::automatic;
        break;
    case F::swing:
        s.unit = Unit::percent;
        s.mod = ModScale::automatic;
        break;
    }
    return s;
}

constexpr auto lane(int m, const hba::core::LaneDefaults& defaults) {
    return hba::core::writeLane<ParamSpec>(
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, kLaneOrder, defaults, kLaneDesign), laneSpec);
}

inline constexpr ParamSpec kFixedRows[]{
    // Bank 0 (0..7): Macros
    makeCont(ParamId::macro1, "macro1", "Macro 1", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro2, "macro2", "Macro 2", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro3, "macro3", "Macro 3", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro4, "macro4", "Macro 4", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro5, "macro5", "Macro 5", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro6, "macro6", "Macro 6", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro7, "macro7", "Macro 7", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),
    makeCont(ParamId::macro8, "macro8", "Macro 8", Section::macros, 0.0f, 1.0f, 0.0f, Unit::percent, 1.0f, true,
             ModScale::none),

    // Bank 1 (8..15): Glide
    mutates(0.35f, makeCont(ParamId::morph, "morph", "Morph", Section::glide, 0.0f, 1.0f, 1.0f, Unit::percent)),
    mutates(0.35f, makeCont(ParamId::glide, "glide", "Glide", Section::glide, 0.0f, 2000.0f, 90.0f, Unit::ms, 0.35f)),
    mutates(0.35f,
            makeCont(ParamId::reach, "reach", "Reach", Section::glide, 0.25f, 12.0f, 1.5f, Unit::semitones, 0.0f)),
    mutates(0.35f, makeCont(ParamId::focus, "focus", "Focus", Section::glide, 0.0f, 1.0f, 0.4f, Unit::percent)),
    mutates(0.25f, makeCont(ParamId::shift, "shift", "Shift", Section::glide, -24.0f, 24.0f, 0.0f, Unit::semitones,
                            1.0f, true, ModScale::linear, 24.0f)),
    mutates(0.35f, makeCont(ParamId::stretch, "stretch", "Stretch", Section::glide, -1.0f, 1.0f, 0.0f, Unit::percent)),
    mutates(0.35f, makeCont(ParamId::formant, "formant", "Formant", Section::glide, 0.0f, 1.0f, 0.0f, Unit::percent)),
    mutates(0.35f, makeCont(ParamId::detune, "detune", "Detune", Section::glide, 0.0f, 50.0f, 0.0f, Unit::cents)),

    // Bank 2 (16..23): Target
    makeChoice(ParamId::target, "target", "Target", Section::target, choices::target, 0),
    makeChoice(ParamId::root, "root", "Root", Section::target, choices::root, 0),
    makeChoice(ParamId::notes, "notes", "Notes", Section::target, choices::notes, 2),
    makeChoice(ParamId::octave, "octave", "Octave", Section::target, choices::octave, 1),
    mutates(0.35f, makeCont(ParamId::odd, "odd", "Odd", Section::target, 0.0f, 1.0f, 0.0f, Unit::percent)),
    makeToggle(ParamId::follow, "follow", "MIDI Notes", Section::target, true),
    makeToggle(ParamId::hold, "hold", "Hold", Section::target, false),
    mutates(0.32f, makeCont(ParamId::texture, "texture", "Texture", Section::target, 0.0f, 1.0f, 1.0f, Unit::percent)),

    // Bank 3 (24..31): Stack
    mutates(0.32f, makeCont(ParamId::stack, "stack", "Stack", Section::stack, 0.0f, 1.0f, 0.0f, Unit::percent)),
    mutates(0.25f, makeChoice(ParamId::voicing, "voicing", "Voicing", Section::stack, choices::voicing, 0)),
    mutates(0.25f,
            makeChoice(ParamId::stackRegister, "stackRegister", "Register", Section::stack, choices::stackRegister, 1)),
    mutates(0.35f, makeCont(ParamId::spread, "spread", "Spread", Section::stack, 0.0f, 1.0f, 0.6f, Unit::percent)),
    mutates(0.35f, makeCont(ParamId::bloom, "bloom", "Bloom", Section::stack, 0.0f, 4000.0f, 150.0f, Unit::ms, 0.35f)),
    mutates(0.35f, makeCont(ParamId::strum, "strum", "Strum", Section::stack, 0.0f, 500.0f, 0.0f, Unit::ms, 0.5f)),
    mutates(0.35f, makeCont(ParamId::drift, "drift", "Drift", Section::stack, 0.0f, 50.0f, 0.0f, Unit::cents)),
    mutates(0.28f, makeCont(ParamId::shade, "shade", "Shade", Section::stack, -12.0f, 6.0f, 0.0f, Unit::dB)),

    // Bank 4 (32..39): Echo
    mutates(0.30f, makeCont(ParamId::echo, "echo", "Echo", Section::echo, 0.0f, 1.0f, 0.0f, Unit::percent)),
    mutates(0.25f, makeChoice(ParamId::echoTime, "echoTime", "Echo Time", Section::echo, choices::echoTime, 4)),
    mutates(0.28f,
            makeCont(ParamId::feedback, "echoFeedback", "Feedback", Section::echo, 0.0f, 0.9f, 0.45f, Unit::percent)),
    mutates(0.35f, makeCont(ParamId::resolve, "resolve", "Resolve", Section::echo, 0.0f, 1.0f, 0.5f, Unit::percent)),
    mutates(0.30f, makeCont(ParamId::climb, "climb", "Climb", Section::echo, -12.0f, 12.0f, 0.0f, Unit::semitones, 1.0f,
                            true, ModScale::linear, 12.0f)),
    mutates(0.30f, makeCont(ParamId::echoTilt, "echoTilt", "Echo Tilt", Section::echo, -12.0f, 12.0f, -3.0f, Unit::dB)),
    mutates(0.35f,
            makeCont(ParamId::pingPong, "pingPong", "Ping-Pong", Section::echo, 0.0f, 1.0f, 0.5f, Unit::percent)),
    makeCont(ParamId::duck, "duck", "Duck", Section::echo, 0.0f, 1.0f, 0.0f, Unit::percent),

    // Bank 5 (40..47): Output
    makeToggle(ParamId::guard, "guard", "Low Guard", Section::output, true),
    makeCont(ParamId::guardHz, "guardHz", "Guard Below", Section::output, 40.0f, 300.0f, 110.0f, Unit::hz, 0.0f),
    mutates(0.28f, makeCont(ParamId::tilt, "tilt", "Tilt", Section::output, -12.0f, 12.0f, 0.0f, Unit::dB)),
    mutates(0.25f, makeCont(ParamId::width, "width", "Width", Section::output, 0.0f, 2.0f, 1.0f, Unit::percent)),
    makeCont(ParamId::mix, "mix", "Mix", Section::output, 0.0f, 1.0f, 1.0f, Unit::percent),
    makeCont(ParamId::outputGain, "outputGain", "Output", Section::output, -24.0f, 12.0f, 0.0f, Unit::dB),
    makeToggle(ParamId::limit, "limit", "Limiter", Section::output, true),
    makeCont(ParamId::ceiling, "ceiling", "Ceiling", Section::output, -12.0f, 0.0f, -0.3f, Unit::dB, 1.0f, true,
             ModScale::none),

    // Setup (outside the initial banks)
    mutates(0.25f, makeCont(ParamId::motion, "motion", "Motion", Section::motion, 0.0f, 1.0f, 1.0f, Unit::percent, 1.0f,
                            false)),
    makeChoice(ParamId::audition, "audition", "Audition", Section::output, choices::audition, 0, false),
    // The pitch classes of a Custom Notes target, bit 0 its root: what dragging the Field's lanes or clicking its keys
    // makes. A Major triad until then.
    makeCont(ParamId::customNotes, "customNotes", "Custom Notes", Section::target, 1.0f, 4095.0f, 145.0f, Unit::none,
             1.0f, false, ModScale::none),
};
} // namespace detail

inline constexpr auto kParams = hba::core::hostTable(
    hba::core::joinRows(std::to_array(detail::kFixedRows),
                        detail::lane(0, {.on = 1.0f, .rate = 5, .depth = 0.5f, .hz = 1.0f}),
                        detail::lane(1, {.on = 1.0f, .rate = 4, .depth = 0.5f, .shape = 1, .hz = 0.5f}),
                        detail::lane(2, {.rate = 7, .depth = 0.5f, .shape = 7, .hz = 2.0f}),
                        detail::lane(3, {.rate = 3, .depth = 0.5f, .shape = 6, .hz = 0.25f})),
    {"audition"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);

consteval bool tableIsValid() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (static_cast<std::size_t>(kParams[i].id) != i)
            return false;
        if (kParams[i].featured != (static_cast<int>(i) < kFeaturedCount))
            return false;
    }
    return true;
}
static_assert(tableIsValid(), "kParams order must match ParamId and put the featured parameters first");
static_assert(kFeaturedCount % 8 == 0, "the featured controls form whole banks of eight");

constexpr const ParamSpec& spec(ParamId id) noexcept { return kParams[static_cast<std::size_t>(id)]; }

inline float clampParam(const ParamSpec& s, float value) noexcept HBA_NONBLOCKING {
    return hba::core::clampParam(value, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}
inline float clampValue(const ParamSpec& s, float value) noexcept HBA_NONBLOCKING { return clampParam(s, value); }
inline float toNormalised(const ParamSpec& s, float value) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(value, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}
inline float fromNormalised(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    const bool sign = s.min < 0.0f && s.max > 0.0f;
    return {s.unit, sign, s.id == ParamId::guardHz};
}

std::optional<ParamId> findParam(std::string_view key) noexcept;
std::string_view sectionName(Section section) noexcept;
std::string formatValue(const ParamSpec& s, float value);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

struct Params {
    std::array<float, kParamCount> values{};

    static constexpr Params defaults() noexcept {
        Params p{};
        for (std::size_t i = 0; i < kParams.size(); ++i)
            p.values[i] = kParams[i].def;
        return p;
    }

    constexpr float& operator[](ParamId id) noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept HBA_NONBLOCKING {
        return values[static_cast<std::size_t>(id)];
    }
    constexpr bool flag(ParamId id) const noexcept HBA_NONBLOCKING { return (*this)[id] >= 0.5f; }
    constexpr bool on(ParamId id) const noexcept HBA_NONBLOCKING { return flag(id); }
    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), static_cast<int>(s.min), static_cast<int>(s.max));
    }

    friend bool operator==(const Params&, const Params&) = default;
};

} // namespace cn
