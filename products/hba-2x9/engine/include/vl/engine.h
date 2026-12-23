// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9 polyphonic synthesizer DSP engine (zero-allocation, [[clang::nonblocking]] audio path).
#pragma once

#include "vl/params.h"

#include <hba/dsp/filter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/tuning.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <vector>

namespace vl {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
};

struct TelemetrySnapshot {
    static constexpr std::size_t kOscWavePoints = 64;

    float peakDbLeft = -96.0f;
    float peakDbRight = -96.0f;
    float gainReductionDb = 0.0f;

    // What the newest note plays (its first unison voice), every route, LFO and envelope included, after the
    // engine's clamps; the controls' values while no note sounds. Res is what the filters run (at most 0.99).
    float effCutoff1 = 2400.0f;
    float effCutoff2 = 6500.0f;
    float effDrive = 0.30f;
    float effMorph = 0.25f;
    float effDetune = 0.38f;
    float effFilterBal = 0.0f;
    float effDensity = 5.0f;
    float effRes1 = 0.25f;
    float effRes2 = 0.15f;
    // The LFOs at the block's last sample: each shape's value (-1..1) and the phase it read it at (0..1, the
    // phase actually played: swing, feel, speed and routes included), what it sends its own destination (the
    // value times its depth as the routes set it), its time as played (lfoTime with the routes' moves), and
    // the clock its lane reads before swing: the song's quarter notes for Sync, quarter notes since the newest
    // note for Retrig and Envelope, seconds for Free (since the engine started) and Free R (since the note).
    // For Sync and Retrig, hba::dsp::laneTimePhaseAt(lfoTime[n], lfoClock[n]) is the phase.
    float lfo1Value = 0.0f;
    float lfo2Value = 0.0f;
    float lfo1Phase = 0.0f;
    float lfo2Phase = 0.0f;
    std::array<float, kLfoLaneCount> lfoSend{};
    std::array<float, kLfoLaneCount> lfoDepth{}; // the depth applied, routes included: what lfoSend can reach
    std::array<hba::dsp::LaneTime, kLfoLaneCount> lfoTime{};
    std::array<double, kLfoLaneCount> lfoClock{};
    float envFiltValue = 0.0f;
    float envAmpValue = 0.0f;

    int activeVoices = 0;
    int activeNote = -1;
    bool sounding = false;

    std::array<float, kOscWavePoints> oscWave{};
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>, "the editor reads telemetry through a lock-free copy");

// Where the editor's signal-path display listens. Each tap is mono, at the host sample rate, and
// weighted by every sounding voice's amplitude envelope, so the display fades with the note.
enum class StageTap : std::uint8_t {
    sourceA,   // what feeds Filter 1 (the full mix, or Osc 1 + Sub in Split)
    sourceB,   // what feeds Filter 2 when it reads the source directly (Parallel, Split)
    filter1,   // Filter 1 output, before the saturator
    saturator, // saturator output, wherever the routing places it
    filter2,   // Filter 2 output
    voices,    // summed voices, before character and effects
    output,    // final output, after effects and the limiter
    count
};
inline constexpr std::size_t kStageTapCount = static_cast<std::size_t>(StageTap::count);

// Lock-free history of the stage taps: one writer (audio thread), one reader (editor).
// Every cell is an atomic, so a read that overlaps a write is never a data race. A read the writer
// lapped while it was copying is noticed afterwards and taken again.
class StageScope {
  public:
    static constexpr std::size_t kCapacity = 8192;
    static constexpr std::size_t kMaxRead = kCapacity / 2;
    using Frame = std::array<float, kStageTapCount>;

    void push(const Frame& frame) noexcept HBA_NONBLOCKING {
        const std::uint64_t w = written_.load(std::memory_order_relaxed);
        auto& cells = frames_[static_cast<std::size_t>(w) & (kCapacity - 1)];
        for (std::size_t t = 0; t < kStageTapCount; ++t)
            cells[t].store(frame[t], std::memory_order_relaxed);
        written_.store(w + 1, std::memory_order_release);
    }

    // Copies the newest `count` samples of one tap into `dst`, oldest first (zero-filled before the
    // start of the stream). Returns the total number of frames written so far. If the writer keeps
    // overtaking the copy (a render running far faster than real time), `dst` is silence.
    std::uint64_t read(StageTap tap, float* dst, std::size_t count) const noexcept {
        reads_.fetch_add(1, std::memory_order_relaxed);
        const std::size_t n = count < kMaxRead ? count : kMaxRead;
        const auto t = static_cast<std::size_t>(tap);
        for (std::size_t i = 0; i < count - n; ++i)
            dst[i] = 0.0f;
        std::uint64_t w = 0;
        for (int attempt = 0; attempt < kReadAttempts; ++attempt) {
            w = written_.load(std::memory_order_acquire);
            for (std::size_t i = 0; i < n; ++i) {
                const std::uint64_t age = n - i; // 1 = newest
                dst[count - n + i] = age <= w ? frames_[static_cast<std::size_t>(w - age) & (kCapacity - 1)][t].load(
                                                    std::memory_order_relaxed)
                                              : 0.0f;
            }
            // The oldest sample copied is replaced once the writer has moved on by kCapacity - n,
            // and its cell is written just before the count that says so.
            const std::uint64_t after = written_.load(std::memory_order_acquire);
            if (after - w < kCapacity - n)
                return w;
            w = after;
        }
        for (std::size_t i = count - n; i < count; ++i)
            dst[i] = 0.0f;
        return w;
    }

    // How many times an editor has read the scope. The engine stops feeding it when this stops
    // moving, so the taps cost nothing while no editor is open.
    std::uint64_t reads() const noexcept HBA_NONBLOCKING { return reads_.load(std::memory_order_relaxed); }

  private:
    static_assert(std::atomic<float>::is_always_lock_free, "the audio thread must not block on a scope cell");
    static constexpr int kReadAttempts = 3;

    std::array<std::array<std::atomic<float>, kStageTapCount>, kCapacity> frames_{};
    std::atomic<std::uint64_t> written_{0};
    mutable std::atomic<std::uint64_t> reads_{0};
};

class Engine {
  public:
    static constexpr int kMaxVoices = 16;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 2);
    void reset() noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    static constexpr double kTailFloorDb = -90.0;
    // Seconds from the last note-off until the output stays below kTailFloorDb dBFS, at these parameters and as
    // far as the matrix's routes can move them: the tail the host is told.
    double tailSeconds(const Params& params, const ModMatrix& matrix) const noexcept;

    // Custom drawable LFO curves (lanes 0 & 1) & the Modulation Matrix (lock-free audio-thread updates)
    void setCustomLfoCurves(const LfoCurves& curves) noexcept HBA_NONBLOCKING;
    void setModMatrix(const ModMatrix& matrix) noexcept HBA_NONBLOCKING;

    // Resynthesizes mono PCM into Bank #16 ("User WAV"). Call off the audio thread: it builds into a spare slot
    // (three rotate), then publishes the slot index atomically, so the audio thread never blocks. `cycles`: each 512
    // samples are one whole cycle (vl/user_wav.h).
    void loadUserWavetable(const float* monoSamples, std::size_t count, bool cycles = false);
    void clearUserWavetable() noexcept;
    bool hasUserWavetable() const noexcept;

    // MIDI & expression controls (all audio-thread nonblocking). The bend, aftertouch and slide here are channel-wide:
    // every note follows them, except a note on an MPE member channel (below).
    void setPlayMode(PlayMode mode) noexcept HBA_NONBLOCKING;
    void setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING;
    const hba::dsp::TuningTable& tuning() const noexcept HBA_NONBLOCKING;
    void noteOn(int midiNote, float velocity) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setPitchBendRange(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void sustain(bool down) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;
    // Stage Touch Play / Hold audition: lock-free atomic state consumed at block start.
    void setTouchPlayState(bool active, int midiNote, int chordMode = 0) noexcept HBA_NONBLOCKING;

    // MPE: a note on member channel 2..16 is its own voice (or voices, in Unison), which follows that channel's bend
    // (on top of the channel-wide bend), pressure (its Aftertouch) and slide (its MPE Slide) while its key is held.
    // Channel 0 is no channel: such a note plays as every note did before MPE. noteOff releases only the notes played
    // on the same channel.
    void noteOn(int midiNote, float velocity, int channel) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel, float releaseVelocity = 0.0f) noexcept HBA_NONBLOCKING;
    void setChannelBend(int channel, float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING;
    void setChannelSlide(int channel, float norm01) noexcept HBA_NONBLOCKING;
    // A member channel's own pedal: it holds only that channel's notes (the channel-wide sustain holds every note).
    void setChannelSustain(int channel, bool down) noexcept HBA_NONBLOCKING;
    // A member channel's All Notes Off or All Sound Off: its notes let go, its pedal up.
    void releaseChannel(int channel) noexcept HBA_NONBLOCKING;
    // Polyphonic aftertouch on a member channel: that note's pressure, and the channel's for its next note.
    void setNotePressure(int channel, int midiNote, float norm01) noexcept HBA_NONBLOCKING;
    // The member channels' bend range, which the Bend source reads a member's wheel against.
    void setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING;
    // Every member channel back at rest (no bend or pressure, the slide centred, no pedal), and a note still sounding
    // on one on no channel from now on, easing to the channel-wide expression: MPE turned on or off.
    void resetChannels() noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, float* left, float* right,
                 int numSamples) noexcept HBA_NONBLOCKING;

    TelemetrySnapshot telemetry() const noexcept HBA_NONBLOCKING;

    // Stage taps for the editor (lock-free; safe to read from the UI thread while audio runs).
    const StageScope& stageScope() const noexcept;
    double sampleRate() const noexcept;

    // What the saturator does to a sine at a given drive, for display. Fills `shaped` with one cycle
    // of output for one cycle of unit sine input (count samples). Runs a private saturator: not for
    // the audio thread.
    static void saturatorCycle(SatType type, float drive01, float* shaped, int count);

    // One cycle of an oscillator's raw shape for display (count samples, factory tables only: the
    // User table reads as its fallback). `voicePos` in [-1, 1] picks a voice of a Hyper swarm.
    // Not for the audio thread.
    static void oscillatorCycle(OscMode mode, int wave, float morph01, float shape01, float detune01, float voicePos,
                                float* cycle, int count);

    // A filter slot's impulse response, for display (count samples at `sampleRate`, unit impulse in).
    // Runs a private filter at a low level, where the ladder is in its linear range. `type` is a
    // Filt1Type, or a Filt2Type when `second` is set. Not for the audio thread.
    static void filterImpulse(bool second, int type, float cutoffHz, float res01, bool postPole1Sat, double sampleRate,
                              float* response, int count);

    // The frequency shifter's shift for a cutoff setting: centred on 1 kHz, exponential out to
    // 1600 Hz either way.
    static double frequencyShiftHz(double cutoffHz) noexcept HBA_NONBLOCKING {
        return hba::dsp::filter_law::shiftHz(cutoffHz);
    }

    static void renderChord(const Params& params, double sampleRate, const std::vector<int>& notes, double holdSeconds,
                            double tailSeconds, int oversamplingFactor, std::vector<float>& outL,
                            std::vector<float>& outR, const ModMatrix& matrix = defaultModMatrix(),
                            const LfoCurves& curves = defaultLfoCurves());

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vl
