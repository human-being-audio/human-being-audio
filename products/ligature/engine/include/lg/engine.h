// SPDX-License-Identifier: AGPL-3.0-or-later
// Ligature's real-time performer. Host-locked: every block derives its position from the host's PPQ (or the preview
// clock while the host is stopped), so loop braces, scrubbing and tempo changes keep it on the host's grid.
// Launches and bridges are scheduled at absolute beats. Every note is sent as lg::playNote() plays its written note
// (velocity, length, octave, strum, swing and the routes), at the sample its played onset falls on, even when that is
// a later block. Zero allocation, [[clang::nonblocking]] verified.
#pragma once

#include "lg/compiled.h"
#include "lg/triple_buffer.h"
#include "lg/voice_renderer.h"

#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstdint>
#include <memory>

namespace lg {

struct Transport {
    double bpm = 122.0;
    double ppq = 0.0;
    bool playing = false;
};

inline constexpr int kMaxMidiOut = 1024;

struct MidiOutEvent {
    int sampleOffset = 0;
    std::uint8_t size = 0;
    std::array<std::uint8_t, 3> data{};
};

struct MidiOutBuffer {
    std::array<MidiOutEvent, kMaxMidiOut> events{};
    int count = 0;
    void clear() noexcept HBA_NONBLOCKING { count = 0; }
    bool push(int sampleOffset, std::uint8_t b0, std::uint8_t b1, std::uint8_t b2) noexcept HBA_NONBLOCKING {
        if (count >= kMaxMidiOut)
            return false;
        auto& e = events[static_cast<std::size_t>(count++)];
        e.sampleOffset = sampleOffset;
        e.size = 3;
        e.data = {b0, b1, b2};
        return true;
    }
};

struct EngineParams {
    int landBars = 4;          // 1 (next bar), 2, or 4 (phrase)
    bool audition = true;      // render the built-in sound (sketch synth, or the studio voices)
    float auditionGain = 0.8f; // linear
    bool beat = true;          // audition drums under the parts
    int outputRole = -1;       // -1 leads: all parts on channels 1-4. 0..3 follows: that part alone, on channel 1.
    bool studioVoices = false; // play through the installed VoiceRenderer (the studio's instruments) when there is one
    std::array<float, kMacroCount> macros{}; // the host's macros, 0..1 (a follower plays with its leader's instead)
};

// What the song plays live (lg::Play), published by the message thread whenever a Play value, route, Motion curve or
// macro name changes; the engine reads it at each block. `revision` is the document's revision it came from.
struct PlayState {
    Play play;
    std::uint64_t revision = 0;
};

enum class CommandKind : std::uint8_t {
    launch,       // index: section. Lands on the Land grid through its bridge.
    launchDirect, // index: section. Lands on the Land grid with no bridge.
    fire,         // index: bridge. Tap: lands on the Land grid.
    hold,         // index: bridge. Starts on the next bar and loops its first bar until release.
    release,      // ends a hold: the bridge plays on and lands
    previewPlay,  // index: item to start from (section index, or 100 + bridge index)
    previewStop,
    audition, // while stopped: index item (as previewPlay), span: the chord to sound for a second
};

struct Command {
    CommandKind kind = CommandKind::launch;
    std::int16_t index = 0;
    std::int16_t span = 0;
};

inline constexpr std::int16_t kPreviewBridgeBase = 100;

inline constexpr int kMaxHoldPass = 8; // a held bridge stops escalating here

// The part of the performance a follower copies from its leader.
struct Performance {
    ItemRef item;
    double anchor = 0.0; // beat where the playing item's current pass began
    int fit = 0;         // bars the playing bridge was squeezed to (0 = full)
    int target = -1;     // section a playing bridge lands on
    bool hold = false;
    int holdPass = 0; // 0 = steady tension, 1 = octave shimmer + lift, 2+ = double-time escalating build
    bool planActive = false;
    int planBridge = -1; // -1: a direct launch
    int planTarget = -1;
    double planStart = 0.0; // beat the bridge (or the direct launch) starts
    int planFit = 0;
    bool started = false;
    // The leader's preview clock, refreshed every block without counting as a change: followers preview with it.
    bool previewing = false;
    double previewBeat = 0.0;
    // The leader's macros, refreshed every block without counting as a change: a follower plays with them, so its part
    // is exactly the leader's.
    std::array<float, kMacroCount> macros{};
    std::uint64_t generation = 0;
};

struct EngineTelemetry {
    bool hostPlaying = false;
    bool previewPlaying = false;
    bool playing = false;
    double beat = 0.0; // the clock at the start of the last block
    double bpm = 122.0;
    Performance performance;
    int playingBars = 4;     // the playing item's length (a squeezed bridge reports its squeezed length)
    float stepInItem = 0.0f; // 0 .. playingBars * 16
    int barsToStart = -1;    // bars until a planned bridge or launch starts, -1 when nothing is planned
    int barsToLand = -1;     // bars until the target section lands
    std::array<std::array<std::uint64_t, 2>, kRoleCount> sounding{}; // 128-bit note masks per part
    float peak = 0.0f;
    std::uint64_t songRevision = 0;
    std::uint64_t playRevision = 0; // the PlayState the engine plays

    // What the routes made of the values. Each destination as the last note it moved took it (its part's velocity,
    // length and octave; swing; strum for chords; the modulators' values for every note); Play's other values at their
    // base and the macros at their values; the rest 0.
    std::array<float, kParamCount> played{};
    // The macros now; Motion, Phrase and Bridge at the block start; Random as the last note drew it.
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{}; // each route's send at the last note it reached
    // The modulators at the block start: their time (lg::motionTime), the clock it reads, and their value.
    std::array<hba::dsp::LaneTime, kMotionCount> motionTime{};
    std::array<double, kMotionCount> motionClock{};
    std::array<float, kMotionCount> motionSend{};
    // The pass of the playing section or bridge at the block start (what Phrase and Retrig read).
    double passStart = 0.0;
    double passBeats = 16.0;
};

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;

    // Message thread: compile into songBuffer().write(), then songBuffer().publish(). The audio thread picks the new
    // song up at its next block and re-reads it from the same timeline position.
    TripleBuffer<CompiledSong>& songBuffer() noexcept { return *songs_; }
    // Message thread: the song's Play, whenever it changes (a change to Play alone needs no new compiled song).
    TripleBuffer<PlayState>& playBuffer() noexcept { return *plays_; }

    // Message thread, before playback: the studio voices. Not owned; must outlive the engine's use of it.
    void setVoiceRenderer(VoiceRenderer* voices) noexcept;

    // Audio thread (the processor drains its command FIFO into this at the start of each block).
    void command(const Command& c) noexcept HBA_NONBLOCKING;
    // Audio thread: a follower adopts its leader's performance (and its macros) before process(). An engine with an
    // output role that is not given one in a block plays with its own macros.
    void follow(const Performance& p) noexcept HBA_NONBLOCKING;
    Performance performance() const noexcept HBA_NONBLOCKING;

    // Writes sample-accurate MIDI into `out` (cleared first) and, when `left`/`right` are not null, the built-in sound.
    void process(const EngineParams& params, const Transport& host, MidiOutBuffer& out, float* left, float* right,
                 int numSamples) noexcept HBA_NONBLOCKING;

    // One-key chords (audio thread, before process()): white keys C4-B5 (MIDI 60-83) play the playing section's own
    // chords (a bridge's destination section while it plays): the bass note on the bass channel, the rest on the
    // chords channel. Other notes are ignored. `sampleOffset` is the event's position in the coming block.
    void inputNote(int note, int velocity, bool on, int sampleOffset) noexcept HBA_NONBLOCKING;

    // Bypass or stop: a note-off for every sounding note at sample 0.
    void releaseAll(MidiOutBuffer& out) noexcept HBA_NONBLOCKING;

    // How long the built-in Keys synth sounds after the last note-off or hit.
    static double sketchTailSeconds() noexcept;

    EngineTelemetry telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<TripleBuffer<CompiledSong>> songs_;
    std::unique_ptr<TripleBuffer<PlayState>> plays_;
    std::unique_ptr<Impl> impl_;
    VoiceRenderer* voices_ = nullptr;
};

} // namespace lg
