// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Stage's engine: the ear, the shared Motion lanes and the matrix, which together play the scene's eight controls. It
// makes no sound. Pure C++20, no JUCE, no threads, no I/O. Engine::process is [[clang::nonblocking]], checked at
// compile time.
#pragma once

#include "st/ear.h"
#include "st/modulation.h"
#include "st/modulators.h"
#include "st/params.h"
#include "st/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <memory>

namespace st {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
};

class Engine {
  public:
    // The control tick: sources, routes and every modulated target are read every this many samples (0.7 ms at 48 kHz,
    // against a video frame's 16).
    static constexpr int kControlInterval = 32;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate); // call outside the audio thread
    void reset() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    // MIDI (audio thread). The last note held is the Key source (glided by Glide) and its velocity the Velocity source.
    void noteOn(int midiNote, float velocity, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void pitchBend(float bipolar) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    // Plays `numSamples` of time over the track's sound, or over no sound at all where `left` is null: then nothing is
    // heard, and no new analysis frame comes.
    void process(const Params& params, const Transport& transport, const float* left, const float* right,
                 int numSamples) noexcept HBA_NONBLOCKING;

    // What the last block played (st/telemetry.h).
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace st
