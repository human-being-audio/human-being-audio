// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The chords the colour pulls toward: four slots a progression steps through with the host's bars (or one held),
// or the notes held on a MIDI keyboard. How a chord is voiced, tuned and spread into voices is defined once here;
// the engine plays it and the editor draws it.
#pragma once

#include "pv/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

namespace pv {

inline constexpr int kChordSlots = 4;
// The most notes (voices) a chord plays: a MIDI chord beyond it keeps its lowest twelve.
inline constexpr int kMaxVoices = 12;

// A chord: its root's pitch class (0 = C) and every pitch class it holds (bit n = pitch class n; the root's bit
// set). An empty chord (mask 0) is a slot the progression skips.
struct Chord {
    std::uint8_t root = 5;       // F
    std::uint16_t mask = 0x01A9; // F Ab C Eb G: F m9
    constexpr bool empty() const noexcept { return (mask & 0x0FFFu) == 0u; }
    constexpr bool operator==(const Chord&) const = default;
};
using Chords = std::array<Chord, kChordSlots>;

// What a new Prism Vein starts with: F m9, Db maj7, Ab, Eb sus2 (a progression a producer would loop).
Chords defaultChords() noexcept HBA_NONBLOCKING;
// A chord from its root and its intervals above the root (semitones).
Chord makeChord(int rootPc, std::initializer_list<int> intervals) noexcept HBA_NONBLOCKING;
// A chord's root forced into its mask and the mask kept to twelve bits.
Chord sanitised(Chord chord) noexcept HBA_NONBLOCKING;

// "F m9", "Db maj7", "Ab", "Eb sus2"; a chord it does not know: its root and the rest ("F (Gb Ab C)").
std::string chordName(const Chord& chord);
std::string_view pitchClassName(int pc) noexcept;

// The notes a chord plays, root first, ascending: the root between A2 and G#3 (MIDI 45..56), every other pitch
// class above it within the octave, all moved by `octave` octaves. Returns how many (at most kMaxVoices).
int chordNotes(const Chord& chord, int octave, std::array<int, kMaxVoices>& notes) noexcept HBA_NONBLOCKING;

// Where a progression is: the slot playing, the next one, and how far through the playing chord (0..1).
struct ProgressionPlace {
    int slot = 0;
    int next = 0;
    double phase = 0.0;
    std::int64_t step = 0; // which chord change this is, counting from bar 1 (changes when the slot does)
};
// Hold plays `chordParam`; a progression steps through the slots that are not empty, starting from `chordParam`
// at bar 1, one chord every kProgressionQuarters[progression] quarter notes of the host's position `ppq`.
ProgressionPlace progressionAt(const Chords& chords, int progression, int chordParam,
                               double ppq) noexcept HBA_NONBLOCKING;

// One chord note as the colour plays it.
struct Voice {
    double hz = 0.0;
    float side = 0.0f; // where it sits in the stereo field before Width and Spin, -1..1
    double level = 1.0, pressure = 0.0, slide = 0.0;
    double velocityGain = 1.0;
    double gain() const noexcept HBA_NONBLOCKING { return level * velocityGain; }
};
struct Voices {
    std::array<Voice, kMaxVoices> voice{};
    int count = 0;
    int rootNote = 53;

    // A lifted string leaves a hole in the bank. Count its fading energy, never its slot or strike velocity.
    double weight(double scale = 1.0) const noexcept HBA_NONBLOCKING {
        double power = 0.0;
        for (int i = 0; i < std::clamp(count, 0, kMaxVoices); ++i) {
            const double level = voice[static_cast<std::size_t>(i)].level;
            power += level * level;
        }
        return scale / std::sqrt(std::max(1.0, power));
    }
};

// Every note's frequency as played: `notes` (root first) moved by `shiftSt` (Shift, its routes and the pitch
// bend), in the tuning (Just: the root's ratios; Neuro: a stretched 2.0045 octave), each voice above the root
// pulled `detuneCt` apart (alternately up and down by half of it), held to 24 Hz .. 0.42 of `sampleRate`.
Voices chordVoices(const std::array<int, kMaxVoices>& notes, int count, double shiftSt, Tuning tuning, double detuneCt,
                   double sampleRate) noexcept HBA_NONBLOCKING;

// Preset and session text: [["F", "Ab", "C", "Eb", "G"], ...] (root first; an empty list is an empty slot).
std::optional<Chords> parseChordsJson(std::string_view json);
std::string serialiseChordsJson(const Chords& chords);

} // namespace pv
