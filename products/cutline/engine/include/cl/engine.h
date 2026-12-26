// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Cutline 3 real-time MIDI engine. Drum notes come only from resolveBar and forEachHit.
// Pure C++20, no JUCE, [[clang::nonblocking]] verified.
#pragma once

#include "cl/groove_state.h"
#include "cl/held_notes.h"
#include "cl/modulation.h"
#include "cl/midi_event.h"
#include "cl/params.h"
#include "cl/pattern.h"
#include "cl/phrase.h"
#include "cl/sent_notes.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/song_loop.h>
#include <hba/dsp/transport_run.h>

#include <array>
#include <cstdint>
#include <memory>
#include <span>

namespace cl {

// A non-interleaved stereo output buffer pair for an aux bus (null pointers indicate a disabled bus).
struct StereoOut {
    float* left = nullptr;
    float* right = nullptr;
};
using AuxOutputs = std::array<StereoOut, kDrumLaneCount>;

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
    // How long the host's whole block is, which the plug-in may play in slices (hba/dsp/transport_run.h).
    double blockSeconds = hba::dsp::TransportRun::kLongestBlockSeconds;
    // The loop the host is going round. A step late or early for its place then still sounds, on the pass it belongs
    // to.
    hba::dsp::SongLoop loop{};
};

// Where the engine is in the active scene's pattern.
struct PlayPosition {
    std::int64_t absBar = 0;  // floor(beat * rate / 4); beat = the transport minus Shift, never below 0
    int barInPattern = 0;     // absBar mod the pattern's bars
    int stepInBar = 0;        // 0..15
    bool fillLive = false;    // this bar plays its fill
    // The Density and Dynamics the drums resolve with: the parameters, or the Density pad's X and Y while it is held.
    // The grid and ribbon resolve with these, so they show what plays.
    float density = 0.5f;
    float dynamics = 0.5f;
    float velocity = 1.0f;  // Velocity as played: every resolved velocity is scaled by it
    float swing = 0.0f;     // the Swing the playing bar plays with (latched at the bar's first hit)
    float rate = 1.0f;      // pattern beats per host beat: Rate, times the Rate pad while it is engaged
    float beatInBar = 0.0f; // 0..4 on the pattern's clock, at the start of the last block
    // The Fill pad while it is held: its X and Y shape the live fill's hits (pads::shapeFill), as the grid draws them.
    bool fillPad = false;
    float padX = 0.5f, padY = 0.5f;
};

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Prepared again, it first ends, in the next process(), every note it has sounding.
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;

    // The Motion modulators' drawn curves, and the modulation matrix.
    void setMotionCurves(const MotionCurves& curves) noexcept HBA_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setGroove(const GrooveState& groove) noexcept HBA_NONBLOCKING;
    // setGroove without the intermediate copy: `pull(GrooveState&)` (a mailbox pull) writes straight into the
    // engine's groove and returns whether it did.
    template <typename Pull> bool pullGroove(Pull&& pull) noexcept HBA_NONBLOCKING {
        if (!pull(grooveStorage()))
            return false;
        grooveChanged();
        return true;
    }

    // Live MIDI input, at sample `offset` of the next block process() renders: C4-F4 (60-65) engage the six pad
    // programs when Pad MIDI is on (drum mode), and every other note plays the kit as the Keys mode says; in MIDI
    // Slicer mode the notes are the chord to slice, or the clip to capture.
    void inputNoteOn(int midiNote, int velocity, double ppq = -1.0, int offset = 0) noexcept HBA_NONBLOCKING;
    void inputNoteOff(int midiNote, double ppq = -1.0, int offset = 0) noexcept HBA_NONBLOCKING;
    void inputSustain(bool down) noexcept HBA_NONBLOCKING;
    void inputAllNotesOff() noexcept HBA_NONBLOCKING;
    // The mod wheel (CC 1, 0..127) and pitch bend (0..16383) played in: the matrix's Mod wheel and Pitch bend sources.
    void inputModWheel(int value) noexcept HBA_NONBLOCKING;
    void inputPitchBend(int value14) noexcept HBA_NONBLOCKING;
    void inputControls(const PlayedControls& controls) noexcept HBA_NONBLOCKING; // both at once, as an export has them

    // A lane's drum struck from the editor (an audition pad): its note goes out at the start of the next block, at
    // `velocity` (1..127), with a short note-off after it, and sounds the audition kit when it is on.
    void strikeLane(int lane, int velocity) noexcept HBA_NONBLOCKING;

    // Writes sample-accurate MIDI into `outMidi` and, when `left` and `right` are not null, the audition kit. Every
    // block reads the routes at its start: the drums, the pads and the slicer play the parameters as the routes move
    // them.
    void process(const Params& params, const Transport& transport, MidiEventBuffer& outMidi, float* left, float* right,
                 int numSamples) noexcept HBA_NONBLOCKING;
    // Multi-output overload: lanes whose `voiceNOutput` targets a connected aux bus render dry into `aux[bus - 1]`,
    // while lanes targeting Main (or a disabled aux bus) render through the shared bus into `left` and `right`.
    void process(const Params& params, const Transport& transport, MidiEventBuffer& outMidi, float* left, float* right,
                 int numSamples, const AuxOutputs& aux) noexcept HBA_NONBLOCKING;

    // How long the kit (and the slicer's stabs) sound after the last strike or note-off, at whichever end of their
    // travel the routes make the kit ring longest.
    static double auditionTailSeconds(const Params& params, const ModRoutes& routes) noexcept;

    // Bypass: ends every note Cutline has sounding and the bend it left, in `outMidi` (cleared first), at sample 0,
    // silences the kit and the stabs, and forgets the transport, so the next process() starts afresh instead of
    // catching up on the bypassed time or ringing on from before it. The keys, pedal and wheels held stay held.
    void releaseAll(MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING;

    // A host's reset: the kit and the stabs fall silent, keys, pedal and wheels go to rest, and the next process()
    // starts afresh, first writing a note-off for every note Cutline has sounding. What reset() also clears, the clip
    // captured from the player and the scene playing, stays.
    void silence() noexcept HBA_NONBLOCKING;

    // Telemetry for the 60 Hz UI.
    // The note-ons the last process() call sent, drum and slicer alike, in time order.
    std::span<const SentNote> sentNotes() const noexcept HBA_NONBLOCKING;
    PlayPosition position() const noexcept HBA_NONBLOCKING;
    const SlicerPlan& slicerPlan() const noexcept HBA_NONBLOCKING;
    // Changes whenever slicerPlan() does (always in 1..2^31-1), so telemetry copies the ~18 KB plan only then.
    std::uint32_t slicerPlanRevision() const noexcept HBA_NONBLOCKING;
    HeldNotes activeHeldNotes() const noexcept HBA_NONBLOCKING;
    int activeScene() const noexcept HBA_NONBLOCKING;
    int pendingScene() const noexcept HBA_NONBLOCKING;
    int activePadProgram() const noexcept HBA_NONBLOCKING;
    int pendingPadProgram() const noexcept HBA_NONBLOCKING;
    bool padEngaged() const noexcept HBA_NONBLOCKING;
    std::uint8_t midiPadMask() const noexcept HBA_NONBLOCKING;
    int capturedClipCount() const noexcept HBA_NONBLOCKING;
    // The host position the last block started at (quarter notes, before Shift): the Motion modulators' clock.
    double hostPpq() const noexcept HBA_NONBLOCKING;
    // What the routes made of the parameters in the last block: every value as played, each source, each route's
    // send, and the Motion modulators' time and value.
    const ModReading& modulation() const noexcept HBA_NONBLOCKING;
    std::array<float, kDrumLaneCount> laneHitFlashes() const noexcept HBA_NONBLOCKING;
    std::uint64_t activeNotesLowMask() const noexcept HBA_NONBLOCKING;
    std::uint64_t activeNotesHighMask() const noexcept HBA_NONBLOCKING;
    bool isPlaying() const noexcept HBA_NONBLOCKING;

  private:
    GrooveState& grooveStorage() noexcept HBA_NONBLOCKING;
    void grooveChanged() noexcept HBA_NONBLOCKING;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cl
