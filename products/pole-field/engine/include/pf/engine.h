// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Pole Field's DSP engine: the 14-pole filterbank (seven pole-zero sections morphed across a cube's eight corners)
// oversampled with its drive, the mono sub lock under an LR4 split, audio-rate FM, the envelope follower, the
// limiter, and the shared modulation (four Motion modulators, the follower, the note, bend, wheel, slide, pressure
// and eight macros through a 32-slot matrix, read every 8-sample control tick). Its sections and drive are built
// from the formulas the editor draws (pf/response.h), and everything it plays it reports (pf/telemetry.h).
// Pure C++20, no JUCE, no threads, no I/O. Engine::process is [[clang::nonblocking]], checked at compile time.
#pragma once

#include "pf/cubes.h"
#include "pf/modulation.h"
#include "pf/modulators.h"
#include "pf/params.h"
#include "pf/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <array>
#include <memory>

namespace pf {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
};

class Engine {
  public:
    // The control tick: sources, routes and every modulated target are read every this many samples (and the
    // sections' coefficients worked out again).
    static constexpr int kControlInterval = 8;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Sets the rate and the oversampling (2, 4 or 8; anything else plays 4) and allocates the limiter's look-ahead:
    // call it outside the audio thread. A block may be any length: process() runs sample by sample and holds nothing
    // sized by a block.
    void prepare(double sampleRate, int oversamplingFactor = 4);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what the effect holds of its input and keeps the notes and controllers: a host's bypass ends
    // with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setImprint(const ImprintData& imprint) noexcept HBA_NONBLOCKING;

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

    // The oversamplers' round trip, the lattice's alignment and the limiter's look-ahead, in samples.
    int latencySamples() const noexcept HBA_NONBLOCKING;
    int oversamplingFactor() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;

    // How long the output keeps sounding once the input falls silent, down to -90 dBFS, at these settings (with
    // `imprint` on the Imprint cube) and as far as the routes can move them. Of the parameters it reads only
    // kTailParams.
    double tailSeconds(const Params& params, const ModRoutes& routes, const ImprintData& imprint) const noexcept;
    static constexpr std::array<ParamId, 19> kTailParams{
        ParamId::cube,    ParamId::topology, ParamId::stages,    ParamId::drivePos,  ParamId::foldType,
        ParamId::subLock, ParamId::morphX,   ParamId::morphY,    ParamId::morphZ,    ParamId::transform,
        ParamId::drive,   ParamId::asym,     ParamId::spread,    ParamId::freq,      ParamId::res,
        ParamId::mix,     ParamId::subSplit, ParamId::inputGain, ParamId::outputGain};
    // What the last block played (pf/telemetry.h).
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pf
