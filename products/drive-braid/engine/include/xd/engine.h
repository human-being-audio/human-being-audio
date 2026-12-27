// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Seven oversampled stems from one complementary split, the shared Motion lanes and a stereo output limiter.
// Pure C++20, no JUCE, no threads, no I/O. Engine::process is [[clang::nonblocking]], checked at compile time.
#pragma once

#include "xd/circuit.h"
#include "xd/modulation.h"
#include "xd/modulators.h"
#include "xd/params.h"
#include "xd/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <memory>

namespace xd {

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

    // Allocates the limiter's buffers. Call outside the audio thread.
    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 4);
    void reset() noexcept HBA_NONBLOCKING;

    // Leaving bypass clears delayed audio without dropping any keys or controllers the host just sent.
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

    // The 5 Hz DC blocker is the slowest state. A second allows over 30 time constants.
    static constexpr double tailSeconds() noexcept { return 1.0; }
    // What the last block played (xd/telemetry.h).
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace xd
