// SPDX-License-Identifier: AGPL-3.0-or-later
// Standard MIDI files of a part, an item or the whole song, for drag-out.
#pragma once

#include "lg/document.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace lg {

inline constexpr int kMidiFilePpq = 960;

// The notes go out as the engine plays them (lg::playNote) with `macros` where the host has them; none given: the
// song's own macro values.
using MacroValues = std::array<float, kMacroCount>;

// One item (a section, or a bridge at full length). With a role: one track on channel 1.
// Without: four tracks, one per part, each on its part's channel (1-4 unless reassigned). Muted parts are left out.
std::vector<std::uint8_t> itemMidiFile(Document& doc, ItemRef item, std::optional<Role> role, double bpm,
                                       const MacroValues* macros = nullptr);

// The song in strip order: each section played `passes` times, then its bridge into the next section. The closing
// bridge back to the first section is left out.
std::vector<std::uint8_t> songMidiFile(Document& doc, std::optional<Role> role, double bpm, int passes = 2,
                                       const MacroValues* macros = nullptr);

struct TimedNote {
    double startBeats = 0.0;
    double endBeats = 0.0;
    int pitch = 60;
    int velocity = 100;
    Role role = Role::chords;
};

// A free list of notes (a captured performance): four tracks, or one track on channel 1 when `role` is given.
std::vector<std::uint8_t> notesMidiFile(const std::vector<TimedNote>& notes, std::optional<Role> role, double bpm);

} // namespace lg
