// SPDX-License-Identifier: AGPL-3.0-or-later
// How Ligature plays a written note: the values each part plays live (velocity, length, octave), the feel (strum
// and swing), the two Motion modulators, and the macros and modulation matrix that move them. One function,
// playNote(), turns a written note into the note sent. The engine calls it for every note it sends and the editor
// for every note it draws, so the piano roll is the MIDI: the truth tests hold the two to the same numbers.
//
// Routes are read at the note: each source is taken at the note's written onset (a macro as the host has it, a
// Motion modulator at that beat, Phrase and Bridge at that point of the pass, Random from the note itself), and the
// destination's played value is fixed for that note when it starts.
#pragma once

#include "lg/nonblocking.h"
#include "lg/params.h"

#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <type_traits>

namespace lg {

// ---- Modulation sources ---------------------------------------------------------------------------
enum class ModSource : std::uint8_t {
    off,
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,
    motion1, // the Motion modulators, -1..1, after their depth
    motion2,
    phrase, // 0 at the start of each pass of the playing section or bridge, rising to 1 at its end
    bridge, // as Phrase while a bridge plays, 0 in a section: builds that only happen between sections
    random, // -1..1, drawn from each note (its onset, pitch and part): the same note always draws the same
    count
};
inline constexpr int kModSourceCount = static_cast<int>(ModSource::count);
inline constexpr int kModSlotCount = 16;

struct ModSourceInfo {
    std::string_view name; // menus and JSON: "Macro 3", "Motion 1", "Phrase"
    std::string_view tag;  // on controls and the source strip: "M3", "MO1", "PHR"
    bool bipolar = false;
};
const ModSourceInfo& modSourceInfo(ModSource s) noexcept;
std::optional<ModSource> modSourceFromName(std::string_view name) noexcept;
constexpr ModSource macroSource(int k) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + k);
}

struct ModRoute {
    ModSource source = ModSource::off;
    ParamId dest = ParamId::chordsVelocity; // a destination (isDestination)
    float amount = 0.0f;                    // -1..1
    hba::dsp::MapCurve map{};               // how the route bends its source; empty is straight through
    bool active() const noexcept LG_NONBLOCKING { return source != ModSource::off && amount != 0.0f; }
    bool operator==(const ModRoute&) const = default;
};

// ---- What the song plays live ----------------------------------------------------------------------
struct Motion {
    int shape = 0;      // kMotionShapeChoices (hba::dsp::LaneWaveform order)
    int mode = 0;       // 0 Sync, 1 Retrig (kMotionModeChoices)
    int length = 3;     // index into hba::dsp::kLaneLengthQuarters (3: 4 bars)
    int feel = 0;       // hba::dsp::LaneFeel
    float speed = 1.0f; // played at hba::dsp::laneSpeedStep
    float phase = 0.0f; // degrees
    float swing = 0.5f; // 0.5 .. 0.75
    float depth = 1.0f; // 0..1
    hba::dsp::Curve curve{};
    bool operator==(const Motion&) const = default;
};

struct Play {
    std::array<float, kPartCount> velocity{1.0f, 1.0f, 1.0f, 1.0f}; // 0..2: the written velocity scaled
    std::array<float, kPartCount> length{1.0f, 1.0f, 1.0f, 1.0f};   // 0.05..3: the written length scaled
    std::array<float, kPartCount> octave{};                         // -2..2, played at the nearest whole octave
    float strum = 0.0f;                                             // ms from a chord's lowest note to its highest
    float swing = 0.5f; // 0.5 straight .. 0.75: of each pair of sixteenths, the share the first takes
    std::array<Motion, kMotionCount> motion{};
    std::array<ModRoute, kModSlotCount> matrix{};
    bool operator==(const Play&) const = default;
};
static_assert(std::is_trivially_copyable_v<Play>);

// A Play value by its parameter (destinations and the modulators' settings), and back. Clamped to the range.
float playValue(const Play& play, ParamId id) noexcept LG_NONBLOCKING;
void setPlayValue(Play& play, ParamId id, float value) noexcept LG_NONBLOCKING;
bool isPlayParam(ParamId id) noexcept LG_NONBLOCKING; // a parameter Play holds

// ---- A written note, and the note it plays -------------------------------------------------------------
struct WrittenNote {
    double onset = 0.0;      // absolute beats (quarter notes): where the note is written to start in this pass
    double end = 0.0;        // absolute beats
    int pitch = 60;          // as written
    int velocity = 100;      // 1..127, as written
    int part = 0;            // lg::Role
    int chordVoice = 0;      // chords: the note's place in the chord it starts with, lowest first; others 0
    int chordVoices = 1;     // chords: how many notes start together; others 1
    double nextOnset = -1.0; // bass and melody: the next note's written onset (absolute beats), or -1
    int nextPitch = 0;       // bass and melody: the next note's written pitch
};

// Where the note sits in the music: what the routes read.
struct PlayContext {
    double passStart = 0.0; // absolute beat where the playing pass of the section or bridge began
    double passBeats = 16.0;
    bool bridge = false;
    double bpm = 122.0;
    std::array<float, kMacroCount> macros{}; // 0..1, as the host has them
    int holdPass = 0;                        // a held bridge's pass: 1 lifts the arp an octave, 2+ pushes harder
};

struct PlayedNote {
    double on = 0.0;  // absolute beats
    double off = 0.0; // absolute beats
    int pitch = 60;
    int velocity = 0; // 1..127; 0: the note is not played (its part's velocity is 0%)
};

// What the routes made of the values at one note: every destination as played, each source and each route's send.
struct PlayReading {
    std::array<float, kParamCount> played{};     // destinations only; others are left as they are
    std::array<float, kModSourceCount> source{}; // each source at the note
    std::array<float, kModSlotCount> route{};    // each route's send (its source through its map, x amount)
};

// Every source at absolute beat `beat` (Random from `randomSeed`), and the destinations they move.
PlayReading readAt(const Play& play, const PlayContext& context, double beat,
                   std::uint32_t randomSeed) noexcept LG_NONBLOCKING;

// The note sent for a written note. `reading`, when given, receives what the routes made of it.
PlayedNote playNote(const Play& play, const WrittenNote& note, const PlayContext& context,
                    PlayReading* reading = nullptr) noexcept LG_NONBLOCKING;

// The deterministic seed Random reads for a note: from its written onset, pitch and part.
std::uint32_t noteSeed(double onset, int pitch, int part) noexcept LG_NONBLOCKING;

// ---- The Motion modulators ----------------------------------------------------------------------------
// A modulator's time as it plays with `reading`'s values (its speed, phase and swing as routed): what the editor
// draws its grid, playhead and timeline from (hba::dsp::laneTimePhase reads it).
hba::dsp::LaneTime motionTime(const Play& play, int motion,
                              const PlayReading* reading = nullptr) noexcept LG_NONBLOCKING;
// The clock that time reads at absolute beat `beat`: the host's beat for Sync, the pass's own for Retrig.
double motionClock(const Play& play, int motion, const PlayContext& context, double beat) noexcept LG_NONBLOCKING;
// The shape's value at a phase, -1..1, before depth (Drift needs the unwrapped position in cycles).
double motionShapeValue(const Play& play, int motion, double position) noexcept LG_NONBLOCKING;

} // namespace lg
