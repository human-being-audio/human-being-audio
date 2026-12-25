// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Score.h"
#include <hba/core/drum_map.h>
#include <algorithm>
#include <array>
#include <vector>

namespace afterbar {
namespace drums = hba::core::drums;

inline constexpr int firstGmHit = 35, lastGmHit = 81;

// The piece to try next for each GM hit from 35 to 81 that a kit has no key for, ending at one of the eight pads every
// kit names: toms and hand drums at the floor tom, rides and shakers at the closed hat, cymbals at the crash, wood and
// bells at the side stick.
inline constexpr std::array<std::int8_t, lastGmHit - firstGmHit + 1> nextPiece{
    36, -1, -1, -1, -1, 38, 43, -1, -1, 42, 43, -1, 45, 47, -1, 48, 42, 49, 51, 42, 49, 37, 49, 37,
    51, 50, 47, 50, 47, 45, 50, 47, 37, 37, 42, 42, 37, 37, 42, 42, 37, 37, 37, 50, 47, 42, 51};

// The GM hit whose key a hit leaves on: its own where the kit names one, else that of the nearest piece the kit has. A
// key that is no GM drum has none and answers -1.
constexpr int playedAs(const drums::Map& map, int pitch) {
    while (map.output(pitch) < 0) {
        if (pitch < firstGmHit || pitch > lastGmHit)
            return -1;
        pitch = nextPiece[size_t(pitch - firstGmHit)];
        if (pitch < 0)
            return -1;
    }
    return pitch;
}
static_assert(
    [] {
        for (int kit = 0; kit < drums::count; ++kit)
            for (int hit = firstGmHit; hit <= lastGmHit; ++hit)
                if (playedAs(drums::Map{drums::Kit(kit)}, hit) < 0)
                    return false;
        return true;
    }(),
    "A kit leaves a GM hit without a key, so a take that has it could not be dragged out. Give it a nextPiece.");

// The key a hit leaves on. A key that is no GM drum leaves as it is.
constexpr int sentOn(const drums::Map& map, int pitch) {
    const int hit = playedAs(map, pitch);
    return hit < 0 ? pitch : map.output(hit);
}

// Hits that land on one key share it: a later onset ends the earlier one and a common onset keeps the louder.
inline std::vector<Note> shareKeys(const std::vector<Note>& hits) {
    std::array<int, 128> last{};
    last.fill(-1);
    std::vector<Note> notes;
    notes.reserve(hits.size());
    for (auto n : hits) {
        auto& previous = last.at(size_t(n.pitch));
        if (previous >= 0) {
            auto& held = notes[size_t(previous)];
            if (held.tick == n.tick) {
                if (n.velocity > held.velocity)
                    held = n;
                continue;
            }
            held.length = std::min(held.length, n.tick - held.tick);
        }
        previous = int(notes.size());
        notes.push_back(n);
    }
    return notes;
}

// A clip's notes on the keys its part sends, resolved on the publishing or file-writing thread. Every clip can leave.
// The score and its audition stay in GM.
inline std::vector<Note> outputNotes(const Clip& clip, const drums::Map& map) {
    auto notes = clip.notes;
    for (auto& n : notes)
        n.pitch = sentOn(map, n.pitch);
    return shareKeys(notes);
}
} // namespace afterbar
