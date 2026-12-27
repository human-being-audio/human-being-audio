// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Diptych's DSP engine: two filters from the studio's catalogue (hba/dsp/filter.h), each with its drive, wired
// in series, in parallel or one to a channel (dp/circuit.h), oversampled; the envelope follower, the limiter, and
// the shared modulation (four Motion modulators, the follower, the note, bend, wheel, slide, pressure and eight
// macros through the matrix, read every control tick). It plays the formulas the editor draws
// (dp/circuit.h), and everything it plays it reports (dp/telemetry.h).
// Pure C++20, no JUCE, no threads, no I/O. Engine::process is [[clang::nonblocking]], checked at compile time.
#pragma once

#include "dp/circuit.h"
#include "dp/modulation.h"
#include "dp/modulators.h"
#include "dp/params.h"
#include "dp/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <array>
#include <memory>

namespace dp {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
};

class Engine {
  public:
    // The control tick: sources, routes and every modulated target are read every this many samples (the filters'
    // coefficients follow every sample, as the targets are smoothed).
    static constexpr int kControlInterval = 8;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Allocates the filters' delay lines and the limiter's buffers. Call outside the audio thread.
    void prepare(double sampleRate, int oversamplingFactor = 4);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what the effect holds of its input and keeps the notes and controllers: a host's bypass ends
    // with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    // MIDI (audio thread). The last note held is the Key source (glided by Glide); the bend, wheel, slide (CC74)
    // and pressure are sources too: they move what the matrix routes them to.
    void noteOn(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    // Processes `numSamples` of stereo audio in place, with an optional stereo sidechain.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    // The oversamplers' round trip and the limiter's look-ahead, in samples (the filters add none).
    int latencySamples() const noexcept HBA_NONBLOCKING;
    int oversamplingFactor() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;

    // How long the output keeps sounding once the input falls silent, down to -90 dBFS, at these settings and as
    // far as the routes can move them. Infinite where a filter in the circuit sounds on its own: a ladder (it seeds
    // its loop with noise, and sings from resonance 0.9) or any model whose resonance can reach the edge of singing.
    // Of the parameters it reads only kTailParams.
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    static constexpr std::array<ParamId, 22> kTailParams{
        ParamId::f1Cutoff, ParamId::f1Res,     ParamId::f1Shape,      ParamId::f1Drive,      ParamId::f1Spread,
        ParamId::f1Level,  ParamId::f1Model,   ParamId::f1On,         ParamId::f2Cutoff,     ParamId::f2Res,
        ParamId::f2Shape,  ParamId::f2Drive,   ParamId::f2Spread,     ParamId::f2Level,      ParamId::f2Model,
        ParamId::f2On,     ParamId::routing,   ParamId::f1Instrument, ParamId::f2Instrument, ParamId::link,
        ParamId::mix,      ParamId::outputGain};
    // What the last block played (dp/telemetry.h).
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dp
