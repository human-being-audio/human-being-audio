// SPDX-License-Identifier: AGPL-3.0-or-later
// The notes a section or bridge plays, as the engine sends them: the document's pattern compiled as the engine
// compiles it, each note read with lg::writtenNote and lg::playNote, the two functions the engine plays with. Every
// picture of the parts draws from here, so what is drawn is the MIDI that goes out (times, pitches, velocities).
#pragma once

#include "theme.h"

#include "lg/compiled.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace lg::ui {

struct ScoreNote {
    float on = 0.0f, off = 0.0f;          // as played, in steps from the item's start (sixteenths)
    float writtenOn = 0.0f, writtenOff = 0.0f;
    int pitch = 60, writtenPitch = 60;
    int velocity = 0; // 1..127 as sent; 0: not played (its part's velocity is 0%)
    int writtenVelocity = 0;
    Role role = Role::chords;
    int span = -1;
    bool pinned = false;
    bool moved() const { return on != writtenOn || off != writtenOff || pitch != writtenPitch; }
};

class Score {
  public:
    Score();
    ~Score();
    // The notes of `item` as they play now (redone when the song, the macros or the playing pass change).
    const std::vector<ScoreNote>& notes(Context& ctx, ItemRef item);
    // A number that changes whenever notes() would give something else.
    std::uint64_t key(Context& ctx, ItemRef item);
    // Each part's pitch range (lowest, highest) in the item, as played.
    std::pair<int, int> range(Context& ctx, ItemRef item, Role role);

  private:
    void rebuild(Context& ctx, ItemRef item);
    std::uint64_t contextKey(Context& ctx, ItemRef item) const;

    std::unique_ptr<CompiledPattern> compiled_;
    std::vector<ScoreNote> notes_;
    std::uint64_t builtKey_ = 0;
    std::uint64_t patternRevision_ = ~0ull;
    ItemRef builtItem_{};
    int builtFit_ = 0;
};

// One Score per editor, shared by the stage and the pages.
Score& scoreOf(Context& ctx);

// The pattern an item plays: a bridge launched late plays squeezed to the bars left (as CompiledSong::pattern picks
// its squeeze), so while it plays that is what every picture draws; otherwise the item at its full length.
int shownFit(const Context& ctx, ItemRef item);
const Pattern& shownPattern(Context& ctx, ItemRef item);

} // namespace lg::ui
