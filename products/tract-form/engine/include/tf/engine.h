// The Tract Form engine: one monophonic voice, its oversampled growl path, the
// phase-locked sub and the output stage. Plain C++, no JUCE.
//
// Threading: prepare() allocates and must not run concurrently with anything
// else. Every other member is real-time safe and is meant to be called from the
// audio thread only; process() and the note methods are compiler-checked
// non-blocking (see tf/nonblocking.h).
#pragma once

#include "tf/modulation.h"
#include "tf/modulators.h"
#include "tf/nonblocking.h"
#include "tf/params.h"

#include <array>
#include <memory>

namespace tf {

struct Transport {
    double bpm = 174.0;
    double ppq = 0.0;
    bool playing = false;
};

// Optional per-block taps for the interface, base rate, time-aligned with the output.
// Any pointer may be null. All are taken before the amp gate.
struct Taps {
    // The sub sine before its low-pass: the master rotated by Fit (and ahead by
    // the low-pass's lag at f0, so the sub at the output sits at fit against
    // the master).
    float* master = nullptr;
    // The mono growl and the sub as they are summed into the output (after their
    // levels, the limiters and Ceiling's gain), before the amp gate.
    float* growl = nullptr;
    // The mono growl just before the growl clipper (after Squash, kGrowlGain
    // and mid/side), for measurement: it runs ahead of the other taps by the
    // clipper's 4x trip and the limiter's delay.
    float* growlPreClip = nullptr;
    float* sub = nullptr;
};

class Engine {
public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Allocates. Not real-time safe. `oversampling` is 2, 4, 8 or 16 (1 is
    // accepted too), and runs as given at every host rate.
    void prepare(double sampleRate, int maxBlockSize, int oversampling);
    void reset() noexcept TF_NONBLOCKING;
    int latencySamples() const noexcept TF_NONBLOCKING;
    int oversamplingFactor() const noexcept TF_NONBLOCKING;  // the factor in use

    void noteOn(int midiNote, float velocity = 1.0f) noexcept TF_NONBLOCKING;
    void noteOff(int midiNote) noexcept TF_NONBLOCKING;
    void sustain(bool down) noexcept TF_NONBLOCKING;
    void allNotesOff() noexcept TF_NONBLOCKING;
    void pitchBend(float semitones) noexcept TF_NONBLOCKING;
    void setPitchBendRange(float semitones) noexcept TF_NONBLOCKING;
    // The expression sources: the mod wheel, slide (CC74 or MPE, 0.5 at rest) and pressure (aftertouch or
    // MPE), each 0..1.
    void setModWheel(float norm01) noexcept TF_NONBLOCKING;
    void setSlide(float norm01) noexcept TF_NONBLOCKING;
    void setPressure(float norm01) noexcept TF_NONBLOCKING;

    // The modulators' drawn curves, played by any modulator whose shape is Custom, and the matrix (empty
    // until set: the parameters play as set). Plain copies: safe to call from the audio thread between
    // blocks.
    void setModCurves(const ModCurves& curves) noexcept TF_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept TF_NONBLOCKING;

    // `transport.ppq` is the position of the block's first sample.
    void process(const Params& params, const Transport& transport,
                 float* left, float* right, int numSamples, Taps taps = {}) noexcept TF_NONBLOCKING;

    // State of the last processed sample, for the interface.
    float currentHz() const noexcept TF_NONBLOCKING;
    bool gateOpen() const noexcept TF_NONBLOCKING;
    int activeNote() const noexcept TF_NONBLOCKING;
    // Look-ahead limiter gain reduction, >= 0. It acts on the growl (the sub is
    // only limited if it alone exceeds the ceiling); this is the larger of the two.
    float gainReductionDb() const noexcept TF_NONBLOCKING;
    // How hard the growl clipper worked over the last block: largest and mean
    // gain reduction in dB (>= 0).
    float growlClipDb() const noexcept TF_NONBLOCKING;
    float growlClipMeanDb() const noexcept TF_NONBLOCKING;
    // Squash's make-up gain in dB after the last block (level-matched over 0.2 s; see squash.h): with
    // tf::feel::squashGainDb it is Squash's transfer at its current operating point.
    float squashMakeupDb() const noexcept TF_NONBLOCKING;
    double modPpq() const noexcept TF_NONBLOCKING;      // the modulators' clock in quarter notes
    double notePpq() const noexcept TF_NONBLOCKING;     // note-relative clock for Retrig and Envelope
    double freeSeconds() const noexcept TF_NONBLOCKING; // monotonic free-running clock in seconds for Free
    double noteSeconds() const noexcept TF_NONBLOCKING; // note-relative elapsed seconds for Free R
    // Updated every control period, sounding or idle, by the code that moves the sound.
    const ModulationState& modulation() const noexcept TF_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
