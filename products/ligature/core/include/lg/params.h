// SPDX-License-Identifier: AGPL-3.0-or-later
// Every value Ligature shows a control for, in one table that the host layout, the editor (the studio kit's
// parameter table) and the engine all read. The first ones are host parameters: the eight macros (the first bank
// Push and Live show), then the performance settings. The rest live in the song (saved with it, undone through
// the document): what each part plays live (velocity, length, octave), the feel (strum, swing), the two Motion
// modulators, and the settings the song is written from (style, density, register, rate, energy, mood).
#pragma once

#include <hba/core/value_text.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace lg {

inline constexpr int kPartCount = 4; // chords, bass, melody, arp: the order of lg::Role
inline constexpr int kMacroCount = 8;
inline constexpr int kMotionCount = 2;

enum class ParamId : int {
    // ---- Host parameters, in host order ----
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,
    land,
    scene,
    audition,
    level,
    beat,
    keyChords,
    voices,
    role,
    linkGroup,
    // ---- Song: played live, per note (modulation destinations) ----
    chordsVelocity,
    bassVelocity,
    melodyVelocity,
    arpVelocity,
    chordsLength,
    bassLength,
    melodyLength,
    arpLength,
    chordsOctave,
    bassOctave,
    melodyOctave,
    arpOctave,
    strum,
    swing,
    motion1Speed,
    motion1Phase,
    motion1Swing,
    motion1Depth,
    motion2Speed,
    motion2Phase,
    motion2Swing,
    motion2Depth,
    // ---- Song: the modulators' settings ----
    motion1Shape,
    motion1Mode,
    motion1Length,
    motion1Feel,
    motion2Shape,
    motion2Mode,
    motion2Length,
    motion2Feel,
    // ---- Song: what the notes are written from (changing one writes the song again) ----
    chordsStyle,
    bassStyle,
    melodyStyle,
    arpStyle,
    chordsDensity,
    bassDensity,
    melodyDensity,
    arpDensity,
    chordsRegister,
    bassRegister,
    melodyRegister,
    arpRegister,
    chordsRate,
    bassRate,
    melodyRate,
    arpRate,
    humanize,
    energy,
    mood,
    tempo,
    voiceLead,
    count
};

inline constexpr int kParamCount = static_cast<int>(ParamId::count);
// Parameters below this index are the host's; the rest are the song's.
inline constexpr int kHostParamCount = static_cast<int>(ParamId::chordsVelocity);
inline constexpr bool isHostParam(ParamId id) noexcept { return static_cast<int>(id) < kHostParamCount; }

// Field order inside each per-part run of four.
enum class PartField : std::uint8_t { velocity, length, octave, style, density, reg, rate };
ParamId partParam(int part, PartField field) noexcept;
enum class MotionField : std::uint8_t { speed, phase, swing, depth, shape, mode, length, feel };
ParamId motionParam(int motion, MotionField field) noexcept;
constexpr ParamId macroParam(int k) noexcept { return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + k); }
// The part a per-part parameter belongs to (0..3), or -1.
int partOf(ParamId id) noexcept;
// The modulator a Motion parameter belongs to (0..1), or -1.
int motionOf(ParamId id) noexcept;

enum class ParamKind : std::uint8_t { toggle, choice, real };

// How routes move a destination: in its own units (clamped to its range), in octaves (a log value), or round the
// circle (degrees, wrapped).
enum class ModScale : std::uint8_t { none, linear, octaves, wrap };

struct ParamSpec {
    std::string_view key;  // stable: presets, sessions and the host's parameter IDs
    std::string_view name; // "Bass velocity"
    ParamKind kind = ParamKind::real;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    // real = min + (max - min) * normalised^skew; zero means logarithmic (hba::core::param_math).
    float skew = 1.0f;
    hba::core::Unit unit = hba::core::Unit::none;
    std::span<const std::string_view> choices = {};
    bool automatable = true; // host parameters only
    ModScale mod = ModScale::none;
    // How far a full-depth route moves it: in its units (linear), octaves, or degrees.
    float reach = 0.0f;
    std::string_view group; // the section of the destination menus: "Chords", "Feel", "Motion 1"

    constexpr hba::core::ValueStyle style() const { return {unit, min < 0.0f, false}; }
};

const ParamSpec& spec(ParamId id) noexcept;
std::span<const ParamSpec> paramTable() noexcept;
std::optional<ParamId> paramFromKey(std::string_view key) noexcept;
constexpr bool isDestination(const ParamSpec& s) noexcept { return s.mod != ModScale::none; }
bool isDestination(ParamId id) noexcept;

// The text a control and the host show, and what typing accepts back ("120%", "-1 oct", "35 ms", "1/8T", "Stabs").
std::string formatValue(ParamId id, float real);
std::optional<float> parseValueText(ParamId id, std::string_view text);

// ---- Choices -------------------------------------------------------------------------------------
inline constexpr std::array<std::string_view, 3> kLandChoices{"Next bar", "2 bars", "Phrase"};
inline constexpr std::array<std::string_view, 5> kRoleChoices{"Lead", "Follow chords", "Follow bass", "Follow melody",
                                                              "Follow arp"};
// Automating Scene to a section launches it on the Land grid, through its bridge.
inline constexpr std::array<std::string_view, 5> kSceneChoices{"-", "A", "B", "C", "D"};
// The built-in sound: warm keys, or the studio's own instruments (Torus Glide, Lineage, Strike Body, Datum).
inline constexpr std::array<std::string_view, 2> kVoiceChoices{"Keys", "Studio"};
inline constexpr std::array<std::string_view, 4> kLinkGroupChoices{"Group A", "Group B", "Group C", "Group D"};
inline constexpr std::array<std::string_view, 3> kRegisterChoices{"Low", "Mid", "High"};
inline constexpr std::array<std::string_view, 3> kRateChoices{"Half", "Normal", "Double"};
// The shared lane shapes and the two modes a song's clock offers: the host's bars (Sync), or each pass of the
// playing section or bridge from its first beat (Retrig).
inline constexpr std::array<std::string_view, 9> kMotionShapeChoices{
    "Sine", "Triangle", "Ramp up", "Ramp down", "Square", "Steps", "Custom", "Drift", "ADSR"};
inline constexpr std::array<std::string_view, 2> kMotionModeChoices{"Sync", "Retrig"};

inline int landBars(int choice) noexcept { return choice <= 0 ? 1 : choice == 1 ? 2 : 4; }
inline int landChoice(int bars) noexcept { return bars <= 1 ? 0 : bars == 2 ? 1 : 2; }
// A part's register (-1..1) and rate (0.5, 1, 2) as the choices above index them.
inline int registerChoice(int reg) noexcept { return reg < 0 ? 0 : reg > 0 ? 2 : 1; }
inline float rateOfChoice(int choice) noexcept { return choice <= 0 ? 0.5f : choice == 1 ? 1.0f : 2.0f; }
inline int rateChoice(float rate) noexcept { return rate < 0.75f ? 0 : rate > 1.5f ? 2 : 1; }

} // namespace lg
