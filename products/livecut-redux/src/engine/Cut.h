// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "engine/ExactEquality.h"
#include "hba/dsp/nonblocking.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace lc {
enum class BlockKind : std::uint8_t; // lc/telemetry.h
}

namespace livecut::engine
{

// How a TapeCut cut moves. A cycle cut is the Classic Tape page's: it replays its
// block from the start at the page's speeds, under the cut's fade. The pad's
// motions each read from their own first frame with no fade, so a cut joins the
// next without a seam: play runs at speed 1 (the input itself), stop brakes from
// the track to silence, and spinUp winds from silence back onto the track.
enum class TapeMotion : std::uint8_t { cycle, play, stop, spinUp };

// How a Classic cut reads its block. Tape moves pitch and speed together. Keep plays at the recorded speed, so a repeat
// fills its whole length at its pitch, and half at half that speed, for a halftime bar in the break's own key.
enum class CutRead : std::uint8_t { tape, keep, half };

// One slice of the incoming audio, replayed from the start of its block.
// Durations are in subdivision units, so cutting is independent of tempo and
// sample rate; the player converts them to samples.
struct Cut
{
    double units = 0.0; // time until the next cut starts
    double gate = 1.0;  // fraction of `units` that sounds (the duty cycle)
    float pan = 0.0f;   // -1 is hard left, +1 hard right
    float amp = 1.0f;
    float cents = 0.0f; // pitch offset
    TapeMotion tape = TapeMotion::cycle; // read only by TapeCut
    // False plays the cut with no fade envelope, so a cut that continues the audio
    // before it joins it sample for sample. Only the pad's Rush and Loops clear it.
    bool fade = true;
    // The pad's Loops: 0 reads the block's own first frame, as every cut does. 1
    // replays the phrase's loop whole, 2 its first half, 3 its first quarter and 4
    // its first eighth. A block's cuts are all replays or none are.
    std::uint8_t loopLevel = 0;
    CutRead read = CutRead::tape;
};

// The motion, the fade, the loop level and the read fit in the tail padding, so a cut, and every block plan, stays four
// doubles.
static_assert (sizeof (Cut) == 4 * sizeof (double));

// Whether a cut read as tape plays off the recorded speed: a block's first cut plays the input as it arrives, so it can
// only fall behind it.
inline bool tapePitched(const Cut& cut, std::size_t index) noexcept HBA_NONBLOCKING {
    return std::abs(cut.cents) > 1.0e-3f && (index > 0 || cut.cents < 0.0f);
}

// The largest block is a CutProc11 stutter: under a bar of units, at up to 8 cuts per unit.
inline constexpr std::size_t maxCutsPerBlock = 256;

// Fixed-capacity real-time cut list (zero heap allocation, [[clang::nonblocking]]-safe).
struct CutList {
    std::array<Cut, maxCutsPerBlock> storage{};
    std::size_t count = 0;
    // What kind of block the procedure chose (lc/telemetry.h; 0 is lc::BlockKind::plain). It never changes a cut.
    lc::BlockKind kind{};

    void clear() noexcept HBA_NONBLOCKING {
        count = 0;
        kind = {};
    }
    bool empty() const noexcept HBA_NONBLOCKING { return count == 0; }
    std::size_t size() const noexcept HBA_NONBLOCKING { return count; }
    Cut* data() noexcept HBA_NONBLOCKING { return storage.data(); }
    const Cut* data() const noexcept HBA_NONBLOCKING { return storage.data(); }
    Cut* begin() noexcept HBA_NONBLOCKING { return storage.data(); }
    Cut* end() noexcept HBA_NONBLOCKING { return storage.data() + count; }
    const Cut* begin() const noexcept HBA_NONBLOCKING { return storage.data(); }
    const Cut* end() const noexcept HBA_NONBLOCKING { return storage.data() + count; }
    Cut& operator[](std::size_t i) noexcept HBA_NONBLOCKING { return storage[i]; }
    const Cut& operator[](std::size_t i) const noexcept HBA_NONBLOCKING { return storage[i]; }
    Cut& front() noexcept HBA_NONBLOCKING { return storage[0]; }
    const Cut& front() const noexcept HBA_NONBLOCKING { return storage[0]; }
    Cut& back() noexcept HBA_NONBLOCKING { return storage[count - 1]; }
    const Cut& back() const noexcept HBA_NONBLOCKING { return storage[count - 1]; }
    void push_back(const Cut& cut) noexcept HBA_NONBLOCKING {
        if (count < maxCutsPerBlock)
            storage[count++] = cut;
    }
    void assign(std::size_t n, const Cut& cut) noexcept HBA_NONBLOCKING {
        count = std::min(n, maxCutsPerBlock);
        for (std::size_t i = 0; i < count; ++i)
            storage[i] = cut;
    }
    void resize(std::size_t n) noexcept HBA_NONBLOCKING { count = std::min(n, maxCutsPerBlock); }
    operator std::span<const Cut>() const noexcept HBA_NONBLOCKING { return {storage.data(), count}; }
    operator std::span<Cut>() noexcept HBA_NONBLOCKING { return {storage.data(), count}; }
};

struct BlockContext
{
    double unitsDone = 0.0;   // units already played in this phrase
    double phraseUnits = 0.0; // length of this phrase in units
    int unitsPerBar = 8;      // the subdivision
    double beatsPerBar = 4.0; // quarter notes per bar, e.g. 3 for 3/4 and for 6/8
    double beatsPerSecond = 0.0; // the tempo when the block is planned; 0 if unknown
    bool loopCaptured = false; // the pad's Loops: this phrase's loop is recorded, so its passes replay it
};

// Every setting the cut procedures read. The original procedures keep their defaults.
struct CutParameters
{
    int minPhraseBars = 1;
    int maxPhraseBars = 4;
    float minAmp = 1.0f;
    float maxAmp = 1.0f;
    float minPan = -0.2f;
    float maxPan = 0.2f;
    float minCents = 0.0f;
    float maxCents = 0.0f;
    double dutyCycle = 1.0;     // gate of regular cuts
    double fillDutyCycle = 1.0; // gate of stutters, rolls and fills
    float repeatDecay = 0.0f;   // 0..1: gain drop per consecutive repeat in a block (up to -6 dB/step)
    bool stretch = false;       // a cut's pitch leaves its speed alone, and halftime its pitch
    bool straight = false;      // Every cut on even divisions of the beat; unrelated to WarpCut's straightChance

    // CutProc11
    double stutterChance = 0.8;
    double stutterArea = 0.5;   // a stutter may start once fewer than this many bars remain
    int minRepeats = 0;         // extra plays of a cut after the first
    int maxRepeats = 1;

    // WarpCut
    double straightChance = 0.3;
    double regularChance = 0.5;
    double ritardChance = 0.5;
    double accel = 0.9;         // ratio between successive cuts of an accelerating roll

    // SQPusher
    double activity = 0.5;

    // Bounce
    double bounceChance = 0.4;
    double ratchetChance = 0.7;
    int climb = 7; // semitones
    double halftimeChance = 0.15;

    // Rush
    double rollBeats = 0.0; // the roll before each bar line, in beats, at most 4; 0 plays no roll
    double rollCurve = 0.0; // -1 drags hardest, 0 is even, +1 rushes hardest
    double rollCents = 0.0; // the pitch of a roll's last cut, relative to its first

    // Loops
    double loopBars = 0.0; // the outer loop as a fraction of the bar: 1, 1/2 or 1/4; 0 plays no loop
    int loopDepth = 0;     // the levels nested inside it, 0 to 3
    LIVECUT_EXACT_EQUALITY(CutParameters)
};

inline double totalUnits(std::span<const Cut> cuts) noexcept HBA_NONBLOCKING {
    double total = 0.0;

    for (const auto& cut : cuts)
        total += cut.units;

    return total;
}

} // namespace livecut::engine
