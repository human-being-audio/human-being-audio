// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Engine::Impl, shared by engine.cpp (transport, scheduling, emitting) and pad_programs.cpp (the pads).
#pragma once

#include "cl/drum_kit.h"
#include "cl/engine.h"
#include "cl/hits.h"
#include "cl/midi_event.h"
#include "cl/phrase.h"

#include "stab_synth.h"

#include <hba/dsp/song_loop.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transport_run.h>

#include <array>
#include <cstdint>
#include <limits>

namespace cl {

inline constexpr int kMaxActiveNotes = 32;
inline constexpr int kMaxCapturedEvents = 128;
// A block cannot emit more note-ons than the MIDI buffer holds anyway, so this is the real cap.
inline constexpr int kMaxBlockHits = kMaxMidiEventsPerBlock;
inline constexpr int kMaxBarsPerBlock = 4;     // bars one block can reach into, on one pass round a loop
inline constexpr int kMaxPassesPerBlock = 128; // passes round a loop it can reach into
inline constexpr int kLatchedBars = 16;        // bars whose fill and Swing are kept
inline constexpr int kMaxKitHits = 128;  // onboard hits waiting for their sample, this block's and a flam's next
// A stab event goes out with a MIDI note of its own, or silences them all: at a mode or style change, a pad, a chord
// let go, a stop or a jump, and Drop.
inline constexpr int kMaxStabEvents = kMaxMidiEventsPerBlock + 8;
inline constexpr int kMaxKeyEvents = 64; // notes played in during one block
inline constexpr int kMaxRollKeys = 4;   // Roll keys held at once
inline constexpr double kBeatEps = 1.0e-9;
inline constexpr int kBendCentre = 8192; // pitch bend at rest
// Beat 0 on the window clock, where the pattern's bar 0 starts. The engine is silent before it (host pre-roll and
// count-in): no hit of a bar before bar 0, no slicer, clip, pad or CC. Only bar 0's own early hits (a flam's grace,
// a negative nudge or lane offset on its first steps) may start just before it.
inline constexpr double kTimelineStart = 0.0;

struct Engine::Impl {
    struct ActiveNote {
        bool active = false;
        std::uint8_t channel = 1;
        std::int8_t note = 0;
        double absEndBeat = 0.0;
    };

    struct CapturedEvent {
        double barBeat = 0.0;
        double durBeats = 0.25;
        std::int8_t note = 60;
        std::uint8_t vel = 100;
        std::int64_t bar = 0; // of barsHeard, the one it was played in
        bool active = false;
        bool open = false; // held: its note-off has not arrived yet
    };

    // A note this block will start, in host beats.
    struct BlockHit {
        double beat = 0.0;
        double durBeats = 0.1;
        double rate = 1.0;   // the pattern's clock where it plays: (beat - origin) * rate is its pattern beat
        double origin = 0.0; // its pass round the host's loop, as Block's
        std::int8_t note = 0;
        std::int8_t lane = 0; // drum lane, or the chord voice in MIDI Slicer mode
        std::uint8_t velocity = 0; // its note-on's, or 0 when it is merged into another hit's note
        std::uint8_t strike = 0;   // the onboard sound's, or 0 when another hit of its lane sounds for it
        int mergedInto = -1;       // the hit whose note it is merged into, in blockHits
        bool sent = false;         // its note-on went out
        bool drum = true;
        bool padOn = false;     // played while the pad is engaged (its Y can bias velocity)
        float semitones = 0.0f; // the onboard kit plays it this far from the lane's pitch (Repeat's Fall and Rise)
    };

    // An onboard hit waiting for its sample: `delay` samples from the start of the block being rendered.
    struct KitHit {
        int delay = 0;
        int lane = 0;
        int output = 0;
        double velocity = 0.0;
        kit::Voice voice{};
    };

    // The stab synth's next note-on, note-off (velocity 0) or, at kEveryStab, the end of every note, in the block being
    // rendered.
    struct StabEvent {
        int offset = 0;
        int note = 0;
        int velocity = 0;
    };
    static constexpr int kEveryStab = -1;

    // A note played in: velocity 0 is its note-off.
    struct KeyEvent {
        int note = 0;
        int velocity = 0;
        int offset = 0;
    };

    // A Roll key held: its next hit, in samples from the start of the next block.
    struct RollKey {
        int note = -1;
        int velocity = 0;
        double next = 0.0;
    };

    // The fill decision as latched for one bar, on one pass round the host's loop.
    struct FillLatch {
        std::int64_t bar = std::numeric_limits<std::int64_t>::min();
        std::int64_t pass = 0;
        bool on = false;
    };

    // The Swing one bar plays with, latched when the first of its hits could start: a Swing that moves (a route, a
    // macro, automation) changes the next bar, and never moves a hit across a block boundary, where it could be
    // played twice or not at all.
    struct SwingLatch {
        std::int64_t bar = std::numeric_limits<std::int64_t>::min();
        std::int64_t pass = 0;
        double rate = 0.0; // a bar is a bar at one rate: the Rate pad's switch starts its own
        double swing = 0.0;
    };

    // A lane struck from the editor: its note-off, counted down in samples (it sounds while the transport is
    // stopped too).
    struct Strike {
        int pendingVelocity = 0; // > 0: strike at the start of the next block
        int samplesLeft = -1;    // >= 0: a struck note is sounding
        std::int8_t note = 0;
    };

    // One block's transport and controls, shared by playback and the pad programs.
    struct Block {
        const Params* params = nullptr;
        double hostStart = 0.0;   // the transport at sample 0 of the block, before Shift
        double rawStart = 0.0;    // window beats (the transport minus Shift) at sample 0 of the block
        double windowStart = 0.0; // host beats: notes starting in [windowStart, windowEnd) belong to this block
        double windowEnd = 0.0;
        // A part of the block on one pass round the host's loop: its window is where the pattern is on that pass, and
        // `origin` later is where that sounds in the block.
        double origin = 0.0;
        std::int64_t pass = 0;
        int scene = 0; // the scene that plays, for every source but the pattern, whose steps each have their own
        double beatsPerSample = 0.0;
        int numSamples = 0;
        double rate = 1.0;       // pattern beats per host beat: Rate, times the Rate pad while it is engaged
        double beatsPerMs = 0.0; // pattern beats per millisecond
        NoteMap noteMap = NoteMap::liveRack;
        PadProgram program = PadProgram::repeat;
        bool padOn = false;   // the pad plays this part of the block
        bool fillNow = false; // fillNow, or the Fill pad
        bool isDrum = true;
        float padX = 0.5f;
        float padY = 0.5f;
        float density = 0.5f;  // Density, or the Density pad's X while it is engaged
        float dynamics = 0.5f; // Dynamics, or the Density pad's Y while it is engaged
        float velocity = 1.0f; // Velocity as played
        double bpm = 172.0;
    };

    double sampleRate = 48000.0;
    MotionCurves curves = defaultMotionCurves();
    ModRoutes routes{};
    ModReading mod{};                              // the last block's reading
    MotionPlayback motionPlayback{};
    std::array<double, kMotionCount> lastMotion{}; // what the modulators sent in the last block
    GrooveState groove{};
    std::uint32_t grooveRevision = 0;

    HeldNotes physicalHeld{};
    HeldNotes held{};
    HeldNotes latched{};
    HeldNotes lastEffectiveHeld{};
    bool sustainDown = false;
    bool wasSlicerLatch = false;
    std::uint8_t midiPadHeld = 0;
    int lastMidiPadProg = -1;

    // Clip capture for SlicerStyle::clipSlice: input notes by their place in the bar, replayed as a one-bar loop. A
    // note is dropped once it is two bars old (checked when a note-on arrives) or its slot is reused.
    std::array<CapturedEvent, kMaxCapturedEvents> captured{};
    int capturedCount = 0;
    int capturedWrite = 0;
    // The bars played so far, which a captured note's age counts in: a pass round a loop, or a jump back, starts one
    // as a bar line does, so what was played in goes out of date wherever the host is on its timeline.
    std::int64_t barsHeard = 0;
    double heardPpq = 0.0; // where the last block started, in the bar heard last

    std::array<ActiveNote, kMaxActiveNotes> active{};
    std::array<BlockHit, kMaxBlockHits> blockHits{};
    int blockHitCount = 0;

    // The note-ons this block sent, for the PLAY surface.
    std::array<SentNote, kMaxMidiEventsPerBlock> sent{};
    int sentCount = 0;

    // Quantized scene and pad state. Switch beats are in window time (the transport minus Shift), on the grid of the
    // pattern as it sounds. A step plays from the scene that owns its grid time: the pending scene from
    // sceneSwitchBeat on, the previous scene before sceneFromBeat, otherwise the current scene.
    int currentScene = 0;
    int pendingSceneIdx = -1;
    double sceneSwitchBeat = 0.0;
    int prevScene = 0;
    double sceneFromBeat = std::numeric_limits<double>::lowest();
    int activeProg = 0;
    int pendingProg = -1;
    bool engaged = false;
    bool pendingEngage = false;
    double padSwitchBeat = 0.0;

    // Repeat: the window that is looping, in pattern beats
    double repeatAnchor = 0.0;
    std::int64_t repeatBar = 0;
    bool repeatFill = false;
    double repeatSwing = 0.0;

    std::array<FillLatch, kLatchedBars> fillLatch{};
    std::array<SwingLatch, kLatchedBars> swingLatch{};
    int nextFillLatch = 0, nextSwingLatch = 0; // the slots the next bars take
    const SwingLatch* swingLatched(std::int64_t absBar, std::int64_t pass, double rate) const noexcept HBA_NONBLOCKING;
    std::array<Strike, kDrumLaneCount> strikes{};

    // MIDI Slicer: the compiled phrase, and what it was last compiled from
    SlicerPlan slicerPlanData{};
    SlicerInputs slicerKey{};
    // The values the slicer phrase's current cycle was compiled with, latched when the cycle begins: a Swing, Strum,
    // Gate or tempo that moves (a route, a macro, automation) changes the next cycle, so no note moves across a block
    // boundary. A new chord, style or scene recompiles at once, with the cycle's values.
    Params slicerParams{};
    double slicerBpm = 172.0;
    std::int64_t slicerCycle = std::numeric_limits<std::int64_t>::min();
    std::uint32_t slicerPlanRevision = 1; // 1..2^31-1, bumped whenever slicerPlanData changes
    void bumpSlicerPlanRevision() noexcept HBA_NONBLOCKING {
        slicerPlanRevision = slicerPlanRevision % 0x7fffffffu + 1u;
    }

    bool wasPlaying = false;
    double expectedNextPpq = 0.0;
    hba::dsp::TransportRun run;
    // The host's loop, on the window clock too, whose grid it is. Positions in a block are counted on past its end, and
    // the next block's from where the host then is, so every beat kept from one block to the next goes back with it.
    hba::dsp::SongLoop loop{};
    std::int64_t passNow = 0;   // counted since the song started or jumped: the pass the host is on
    std::int64_t passHeard = 0; // and the one the last block ended on
    int passesBehind = 0;       // passes of this loop the host has been round, whose late notes are still to come
    int passAt(double windowBeat) const noexcept HBA_NONBLOCKING;
    // Where the pattern is at `windowBeat`, on its pass.
    double placeAt(double windowBeat) const noexcept HBA_NONBLOCKING;
    // The first `step` of the grid at or after `windowBeat` that the song comes to, or the loop's next turn when it has
    // none.
    double nextStepAt(double windowBeat, double step) const noexcept HBA_NONBLOCKING;
    void goBack(double beats) noexcept HBA_NONBLOCKING;
    double nextWindowStart = 0.0; // window clock: where the last block's window ended
    double lastBlockRate = 0.0;   // the last block's effective rate, which the fill latches were decided at
    double lastTransportPpq = 0.0;
    EngineMode lastEngineMode = EngineMode::drum;
    SlicerStyle lastSlicerStyle = SlicerStyle::stabChop;

    int lastCc74 = -1;
    int lastCc1 = -1;
    int lastCc11 = -1;
    int lastCc71 = -1;
    int lastPressure = -1;
    int lastBend = kBendCentre; // -1: off centre since before a jump or a reset, so the next bend always goes out

    PlayPosition pos{};
    double lastLanePpq = 0.0;
    std::array<float, kDrumLaneCount> laneFlashes{};
    bool playingState = false;
    bool auditionEnabled = false;

    StabSynth stabs{};
    DrumKit kit{};
    std::array<KitHit, kMaxKitHits> kitHits{};
    int kitHitCount = 0;
    std::array<StabEvent, kMaxStabEvents> stabEvents{};
    int stabEventCount = 0;
    std::array<KeyEvent, kMaxKeyEvents> keyEvents{};
    int keyEventCount = 0;
    std::array<RollKey, kMaxRollKeys> rollKeys{};
    KeysMode lastKeysMode = KeysMode::off;
    // Drop's DJ filter on the onboard kit: where it is (pads::dropFilterPosition), gliding to where Y is.
    hba::dsp::SvfState djLeft{}, djRight{};
    double djPosition = 0.0;
    double djGlide = 0.0;
    // The block's parameters as set, before any route: a hit's voice is read from these with the hit's own sources.
    Params asSet{};
    PlayedControls controls{};
    std::uint32_t hitRandom = 0x9E3779B9u;

    void prepare(double sr); // allocates (the bus filter's comb)
    // Sounds `lane`'s voice as this hit plays it (its velocity and a random value of its own as sources), `offset`
    // samples into the block, `semitones` from the lane's pitch.
    void strikeKit(int lane, int velocity, int offset = 0, double semitones = 0.0) noexcept HBA_NONBLOCKING;
    // Queues an onboard hit of `voice` `delay` samples into the block.
    void queueKit(int lane, const kit::Voice& voice, double velocity, int delay) noexcept HBA_NONBLOCKING;
    // Queues a stab event `offset` samples into the block, after those already queued there.
    void queueStab(int note, int velocity, int offset) noexcept HBA_NONBLOCKING;
    // The block's notes played in, as the Keys mode plays them, and the Roll keys held.
    void playKeys(const Params& params, const Transport& transport, int numSamples) noexcept HBA_NONBLOCKING;
    void clearDedupe() noexcept HBA_NONBLOCKING;
    void centreBend(MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING;
    void reset() noexcept HBA_NONBLOCKING;
    const HeldNotes& effectiveHeld(const Params& params) const noexcept HBA_NONBLOCKING;
    const Pattern& pattern() const noexcept HBA_NONBLOCKING;
    const Pattern& patternOf(const Block& b) const noexcept HBA_NONBLOCKING;
    void flushAllActive(MidiEventBuffer& outMidi, int sampleOffset) noexcept HBA_NONBLOCKING;
    bool triggerNote(std::int8_t noteNum, int velocity, double absEndBeat, int offset,
                     MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING;
    void soundHit(const BlockHit& hit, int velocity, int offset) noexcept HBA_NONBLOCKING;
    void recordSent(const Block& b, const BlockHit& hit, int offset, int velocity) noexcept HBA_NONBLOCKING;
    bool startsBar(double ppq) const noexcept HBA_NONBLOCKING;
    void recordClipNoteOn(int midiNote, int vel, double ppq) noexcept HBA_NONBLOCKING;
    void recordClipNoteOff(int midiNote, double ppq) noexcept HBA_NONBLOCKING;
    void emitContinuousAt(const Params& params, double tickBeat, int offset, MidiEventBuffer& outMidi, bool padOn,
                          float padX, float padY) noexcept HBA_NONBLOCKING;
    int evalVelBias(const Params& params, double beat, bool padOn, float padY) const noexcept HBA_NONBLOCKING;
    bool fillActiveFor(const Pattern& pat, std::int64_t absBar, std::int64_t pass, bool fillNow, int everyBars,
                       double scaledEnd, double beatsPerMs) noexcept HBA_NONBLOCKING;
    double swingFor(std::int64_t absBar, std::int64_t pass, double swing, double scaledEnd, double beatsPerMs,
                    double rate) noexcept HBA_NONBLOCKING;
    // Struck lanes: their note-ons at the block's start, and their note-offs after the block's hits (endStrikes), so a
    // hit of the sequencer's on a struck pitch ends the strike there (endStrikesOn) instead of being cut by it.
    void playStrikes(const Params& params, MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING;
    void endStrikes(int numSamples, MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING;
    void endStrikesOn(std::int8_t note, int offset, MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING;
    int sceneAtGrid(double gridBeat) const noexcept HBA_NONBLOCKING;
    void pushDrumHit(const Block& b, const Pattern& pat, int lane, double hostBeat, double hostDur, int velocity,
                     double semitones = 0.0) noexcept HBA_NONBLOCKING;
    void playPattern(const Block& b) noexcept HBA_NONBLOCKING;
    void pushNoteHit(const Block& b, int note, int voice, double hostBeat, double hostDur,
                     int velocity) noexcept HBA_NONBLOCKING;
    void ensureSlicerPlan(const Block& b, std::int64_t cycle) noexcept HBA_NONBLOCKING;
    void playSlicer(const Block& b) noexcept HBA_NONBLOCKING;
    void playClip(const Block& b) noexcept HBA_NONBLOCKING;
    void playBlock(const Block& b) noexcept HBA_NONBLOCKING;
    template <typename Play> void forEachStretch(const Block& b, Play&& play) noexcept HBA_NONBLOCKING;
    void releaseEndingBy(const Block& b, double beat, bool strict, MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING;
    void emitBlockHits(const Block& b, double silenceAt, MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING;
    void process(const Params& params, const Transport& transport, MidiEventBuffer& outMidi, float* left, float* right,
                 int numSamples, const AuxOutputs* aux = nullptr) noexcept HBA_NONBLOCKING;
    // No hit, tail or filter memory of the kit's or the stabs' is left to sound.
    void clearAudio() noexcept HBA_NONBLOCKING;
    // Every note still sounding ends at the next block's first sample, and no strike waiting is played.
    void releaseAtNextBlock() noexcept HBA_NONBLOCKING;
    void releaseAll(MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING;
    void silence() noexcept HBA_NONBLOCKING;
    void renderAuditionAudio(const Params& params, float* left, float* right, int numSamples,
                             const AuxOutputs* aux = nullptr) noexcept HBA_NONBLOCKING;

    void beginRepeat(double hostBeat, std::int64_t pass, double rate, bool fillNow,
                     int everyBars) noexcept HBA_NONBLOCKING;
    void playRepeat(const Block& b) noexcept HBA_NONBLOCKING;
    void playRoll(const Block& b) noexcept HBA_NONBLOCKING;
};

// Mathematical modulo: the result is in 0..n-1 for negative `a` too.
constexpr int floorMod(std::int64_t a, int n) noexcept HBA_NONBLOCKING { return static_cast<int>(((a % n) + n) % n); }

} // namespace cl
