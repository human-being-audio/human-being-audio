// SPDX-License-Identifier: AGPL-3.0-or-later
// The song as the audio thread sees it: fixed-size, trivially copyable, every bridge pre-generated at every length
// it can be squeezed to. Compiled on the message thread; the engine only reads it.
#pragma once

#include "lg/generate.h"
#include "lg/perform.h"
#include "lg/song.h"

#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstdint>
#include <type_traits>

namespace lg {

class Document;

inline constexpr int kMaxCompiledNotes = 4096;

struct CompiledNote {
    float start = 0.0f; // steps
    float end = 0.0f;
    std::uint8_t pitch = 60;
    std::uint8_t velocity = 100; // 1..127
    std::uint8_t role = 0;
    std::uint8_t span = 0;
    std::uint8_t chordVoice = 0;  // chords: place among the chord notes starting with it (within 1e-4 steps), lowest 0
    std::uint8_t chordVoices = 1; // chords: how many start together; others 1
    std::uint8_t nextPitch = 0;   // bass and melody: the next note's pitch
    float nextStart = -1.0f;      // bass and melody: the next note's start in steps (a section's last note: the first
                                  // note's start plus the pattern's length), -1 when none (a bridge's last note)
};

struct CompiledPattern {
    int bars = 0;
    int count = 0;
    int spanCount = 0;
    bool slamTail = false; // the route ends in a gate: drums drop for the last beat
    std::array<float, 32> spanStarts{};
    std::array<CompiledNote, kMaxCompiledNotes> notes{}; // sorted by start
};

inline constexpr int kMaxBridgeSqueezeBars = 4; // late-launch squeezes (1..4 bars) inside a short phrase

struct CompiledBridge {
    int from = 0;
    int to = 1;
    int bars = 2;
    CompiledPattern full{};                                    // full-length bridge (1, 2, 4, 8, or 16 bars)
    std::array<CompiledPattern, kMaxBridgeSqueezeBars> fits{}; // fits[f - 1]: squeezed to 1..4 bars
};

// The key's own chords for one-key playing: white keys C..B play degrees 1-7.
struct KeyChords {
    std::array<std::array<std::uint8_t, 6>, 7> notes{};
    std::array<std::uint8_t, 7> count{};
};

struct CompiledSong {
    std::uint64_t revision = 0;
    float bpm = 122.0f;
    int sectionCount = 0;
    int bridgeCount = 0;
    std::array<bool, kRoleCount> audible{true, true, true, true}; // mute and solo, applied at output
    std::array<std::uint8_t, kRoleCount> midiChannels{0, 1, 2, 3}; // 0-indexed MIDI output channel per role (0..15)
    std::array<CompiledPattern, kMaxSections> sections{};
    std::array<CompiledBridge, kMaxBridges> bridges{};
    std::array<KeyChords, kMaxSections> keyChords{};
    std::array<std::uint32_t, kMaxSections> sectionUid{}; // Section::uid, for following a section across edits

    // Bridge at `fit` bars (clamped to 1..its length); sections ignore `fit`.
    const CompiledPattern& pattern(ItemRef item, int fit = 0) const noexcept HBA_NONBLOCKING;
    int barsOf(ItemRef item) const noexcept HBA_NONBLOCKING;
    int bridgeIndex(int from, int to) const noexcept HBA_NONBLOCKING; // -1 when the pair has no bridge
};

static_assert(std::is_trivially_copyable_v<CompiledSong>);

void compilePattern(const Pattern& pattern, CompiledPattern& out);

// Note `index` of `pattern` as written, with the pattern's step 0 at absolute beat `itemStartBeat`: onset and end at
// itemStartBeat + step / 4, its chord place, and for bass and melody the next note (nextOnset -1 when none). The
// engine and the editor both build a note this way and play it through playNote().
WrittenNote writtenNote(const CompiledPattern& pattern, int index, double itemStartBeat) noexcept HBA_NONBLOCKING;

// A held bridge from its third pass (holdPass 2 and on) plays each long chord or arp hit (two steps or more) twice, for
// a double-time lift: the first stops short at 48% of its length, a second starts halfway, written at 95% of the
// velocity (sent at the hold's 1.24: about 1.18 of the written). The engine sends these and the editor draws them.
bool heldDouble(const CompiledNote& note, int holdPass) noexcept HBA_NONBLOCKING;
WrittenNote heldFirst(const CompiledPattern& pattern, int index, double itemStartBeat) noexcept HBA_NONBLOCKING;
WrittenNote heldSecond(const CompiledPattern& pattern, int index, double itemStartBeat) noexcept HBA_NONBLOCKING;
// Where the second hit is written, in steps from the item's start.
float heldSecondStep(const CompiledNote& note) noexcept HBA_NONBLOCKING;
void compileSong(const Song& song, CompiledSong& out, std::uint64_t revision);
// The same song, compiled from the document's pattern cache: patterns the editor already built are reused, and the ones
// built here are cached for the editor until the next change. Identical output to compileSong(song, out, revision).
void compileSong(Document& document, CompiledSong& out);

} // namespace lg
