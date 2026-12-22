// SPDX-License-Identifier: GPL-3.0-or-later
// What the engine reports to the editor, once per processing block: the phrase as it is being cut (each block and
// each cut, as planned and played: where it starts, how long it lasts, how much of it sounds, where its read begins
// in the input, its gain, pan, pitch and read speed), the playhead on the host's beat, the input and the output
// over the phrase, the meters, the latency, and the modulation as played. The audio thread copies it into a
// hba::host::TelemetryChannel; the editor reads it once a frame.
//
// Positions are in units of the phrase's grid (Grid: units a bar), counted from the phrase's first bar line, before
// swing: the same musical time the procedures plan in. A cut's source is where its read begins, in the same time: a
// repeat normally replays the block's start. Grain follows the input at each subdivision unless transformed.
#pragma once

#include "lc/modulation.h"
#include "lc/modulators.h"
#include "lc/params.h"
#include "lc/slice_cursor.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace lc {

inline constexpr int kMaxPhraseBars = 8;
inline constexpr int kMaxPhraseBlocks = 160;
inline constexpr int kMaxPhraseCuts = 512;
// The input's and the output's level over the phrase: this many bins a bar.
inline constexpr int kWaveBinsPerBar = 192;
inline constexpr int kWaveBins = kWaveBinsPerBar * kMaxPhraseBars;

// What a block of cuts is, as its procedure chose it.
enum class BlockKind : std::uint8_t {
    plain,      // one cut
    repeat,     // CutProc11: a cut and its repeats
    stutter,    // CutProc11: the stutter roll near the phrase's end
    slice,      // WarpCut: a plain slice
    roll,       // WarpCut: an even roll
    accel,      // WarpCut: a roll that speeds up
    ritard,     // WarpCut: a roll that slows down
    quaver,     // SQPusher: quaver cuts
    semiquaver, // SQPusher: semiquaver cuts
    fill,       // SQPusher: the transcribed fill on the phrase's last bar
    straight,   // Bounce: a straight hit
    bounce,     // Bounce: a triplet bounce against the beat
    ratchet,    // Bounce: the climbing ratchet that closes a phrase
    halftime,   // Bounce: a halftime bar
    track,      // Rush, Loops, Tape stops: the track as it is
    rush,       // Rush: the roll into the bar line
    loop,       // Loops: a replay of the loop (its level in the cut's loopLevel)
    tape,       // Tape: a stop or a cycle
    grain,      // Grain: a fresh strike and its pitched tail on each subdivision
    count
};

inline constexpr std::array<std::string_view, static_cast<std::size_t>(BlockKind::count)> kBlockKindNames{
    "Cut",      "Repeat", "Stutter", "Slice",    "Roll",  "Accel", "Ritard", "Quavers", "Semiquavers", "Fill",
    "Straight", "Bounce", "Ratchet", "Halftime", "Track", "Rush",  "Loop",   "Tape",    "Grain"};

// A cut's flags.
inline constexpr std::uint8_t kCutLive = 1;     // it plays the input as it arrives
inline constexpr std::uint8_t kCutReversed = 2; // it reads backwards
inline constexpr std::uint8_t kCutAligned = 4;  // Studio's attack align moved its source
inline constexpr std::uint8_t kCutStarted = 8;  // the engine has started playing it

struct CutReport {
    float start = 0.0f;         // units into the phrase where it starts
    float units = 0.0f;         // until the next cut starts
    float gate = 1.0f;          // the share of it that sounds, 0..1
    float source = 0.0f;        // units into the phrase where its read begins
    float amp = 1.0f;           // its gain, the accent included
    float pan = 0.0f;           // -1 (left) .. 1 (right)
    float cents = 0.0f;         // its pitch
    float rate = 1.0f;          // how fast it reads its source (2^(cents/1200), a tape's speed at its start)
    std::uint8_t block = 0;     // its block's index in the phrase
    std::uint8_t repeat = 0;    // its place in its block, 0 for the first
    std::uint8_t flags = 0;     // kCut*
    std::uint8_t loopLevel = 0; // Loops: 0 the track, 1 the whole loop, 2 its half, 3 its quarter, 4 its eighth
};

// A drum Flip has laid over a beat. The engine chooses it after hearing the beat's own first drum, so a forecast has
// none.
struct LaidDrum {
    float at = 0.0f; // 0..1 into the beat
    Drum drum = Drum::other;
};

// How early or late the incoming break plays each sixteenth of its bar, in beats, and which of them it has played
// lately.
struct BreakTiming {
    static constexpr std::size_t kSteps = 64; // a bar of sixteen beats
    std::array<double, kSteps> late{};
    std::array<bool, kSteps> heard{};
};

struct BlockReport {
    float start = 0.0f; // units into the phrase
    float end = 0.0f;
    std::uint16_t firstCut = 0;
    std::uint16_t cutCount = 0;
    BlockKind kind = BlockKind::plain;
    std::uint8_t reader = 0;  // internal engine family (0 classic, 1 grain, 2 tape)
    std::uint8_t planned = 1; // 1: the engine planned it; 0: a forecast
    std::int8_t performanceBeat = -1; // 0..15 in a performance, -1 for ordinary cuts
    std::uint8_t gesture = 0;         // 0 leaves the beat intact
    std::uint8_t variant = 0;
    float x = 0, y = 0;
    std::uint8_t drumCount = 0;
    std::array<LaidDrum, 4> drums{};
};

struct PhraseReport {
    std::int64_t bar = 0;     // the host bar the phrase starts on
    double startPpq = 0.0;    // that bar line on the host's timeline, in quarter notes
    std::uint32_t serial = 0; // changes whenever the phrase restarts or a block is added
    std::uint16_t bars = 0;   // 0: no phrase
    std::uint16_t unitsPerBar = 8;
    float beatsPerBar = 4.0f;   // quarter notes a bar (3.5 in 7/8)
    float startUnits = 0.0f;    // a phrase started mid-bar (after a transport start) begins this far in
    std::uint8_t procedure = 0; // choices::captureName, including Phrase, Stretch and Reply
    std::uint8_t reader = 0;    // internal engine family (0 classic, 1 grain, 2 tape)
    std::uint8_t overflow = 0;  // more blocks or cuts than fit: the last ones are left out
    std::uint8_t pad = 0;
    std::uint16_t blockCount = 0;
    std::uint16_t cutCount = 0;
    // What a forecast of this phrase needs beyond its seed and bar: the tempo at its start (its seconds count at
    // it), the free clock at its first block, and what it took over from the phrase before (the engine's
    // PhraseCarry: a Tape stop's spin-up due, whether the Loops pass it begins in was heard, the first cut's
    // ordinal for Tape's Alternate).
    double bpm = 120.0;
    double freeSec = 0.0;
    std::uint64_t fractureOrdinal = 0;
    std::uint8_t tapeSpinUp = 0;
    std::uint8_t loopHeard = 1;
    std::array<BlockReport, kMaxPhraseBlocks> blocks{};
    std::array<CutReport, kMaxPhraseCuts> cuts{};

    float units() const noexcept { return static_cast<float>(bars) * static_cast<float>(unitsPerBar); }
};

// Why the cutter is or is not cutting.
enum class CutStatus : std::uint8_t {
    waiting,    // the host is stopped, or doesn't report its transport
    barTooLong, // a bar lasts longer than the cutter records (8 s)
    starting,   // playing, waiting for the next unit to start
    cutting,
    released, // Play: Held, and nothing holds Cut
    error,    // the stream stopped (a source unavailable, a plan overflowed, the spectral engine fell behind)
};

struct SliceWave {
    SliceCursor cursor{};
    static constexpr std::size_t bins = 256;
    std::array<float, bins> peaks{};
};

struct Telemetry {
    int activePad = -1, pendingPad = -1, padStep = -1, syncError = 0;
    bool calibrated = false, hasTake = false;
    std::array<int, 16> lastTake{};
    // The transport, as the engine last read it.
    bool playing = false;
    bool cutting = false;
    bool engaged = false; // Play: Held: Cut held or latched (always true while Always)
    CutStatus status = CutStatus::waiting;
    float gateGain = 0.0f; // Play: Held: how far the cut is faded in, 0..1
    double hostPpq = 0.0;  // at the last sample heard, latency accounted
    double bpm = 120.0;
    double beatsPerBar = 4.0;
    double sampleRate = 48000.0;
    int latency = 0; // samples the plug-in reports to the host (Studio's look-ahead, the spectral engine's FFT)

    BreakTiming breakTiming{};

    // The phrase as cut, and where its playhead is (units into it, at the last sample heard).
    PhraseReport phrase{};
    double position = 0.0;

    // The level over the phrase (peak absolute value a bin, kWaveBinsPerBar a bar): the input as each moment of the
    // phrase read it, and what Livecut sent out at that moment.
    std::array<float, kWaveBins> inputWave{};
    std::array<float, kWaveBins> outputWave{};
    SliceWave slice{};

    // The meters: sample peaks over the last block, before and after Livecut, and the limiter's gain reduction (dB).
    float inPeakL = 0.0f, inPeakR = 0.0f;
    float outPeakL = 0.0f, outPeakR = 0.0f;
    float limiterGr = 0.0f;

    // The modulation as played: every source now, every route's send now, every parameter as played (a hit-timed
    // destination: the value the last block of cuts took), the modulators as they play.
    std::array<float, kModSourceCount> sources{};
    std::array<float, kModSlotCount> sends{};
    std::array<float, kParamCount> played{};
    ModConfigs mods{};
    std::array<double, kModCount> modClock{}; // each modulator's clock as LaneTime reads it
    std::array<float, kModCount> modSend{};
    std::array<float, kModCount> modPhase{};
};

static_assert(std::is_trivially_copyable_v<Telemetry>, "the audio thread copies it");

} // namespace lc
