// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sendust's DSP engine: physical Jiles-Atherton ferromagnetic hysteresis inside an R-Type WDF
// tape head, 4-head fractional Hermite multi-tap echo matrix with capstan wow/flutter & Doppler
// glide, Kronecker 4x4 dub scattering feedback governed by PassiveEnergyTank, LR4 Mono Sub Anchor,
// pure-wet Transient Shield, sidechain Ducking, look-ahead Limiter, and 32-route modulation matrix.
// Pure C++20, zero-allocation on the audio path, [[clang::nonblocking]] verified.
#pragma once

#include "rm/modulation.h"
#include "rm/modulators.h"
#include "rm/params.h"
#include "rm/tape.h"
#include "rm/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <memory>

namespace rm {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
};

class Engine {
  public:
    static constexpr int kControlInterval = 8;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Allocates all delay rings and limiter buffers. Call outside the audio thread.
    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 2);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what the effect holds of its input and keeps the notes and controllers: a host's bypass ends
    // with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    // MIDI expression (audio thread): Key, Bend, Wheel, Slide (CC74), Pressure, plus MIDI Door.
    void noteOn(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    // Processes stereo audio in place with optional stereo sidechain for follower/ducking.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    int oversamplingFactor() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rm
