// SPDX-License-Identifier: AGPL-3.0-or-later
// Coriolis's DSP engine: 4-node reconfigurable cross-feedback modulation, nonlinear resonance,
// and live audio-morphing space processor with eight hardware-derived node engines, four DP/4
// routing topologies, saturating cross-feedback loops guarded by a PassiveEnergyTank, LR4 Mono
// Sub Shield, 23-model Post Filter + 1 kHz bilinear Tilt, input/sidechain follower with Env->Morph
// and Ducking, safety Limiter, and 32-route modulation matrix with four Motion modulators.
// Pure C++20, zero-allocation on the audio path, [[clang::nonblocking]] verified.
#pragma once

#include "co/field_law.h"
#include "co/modulation.h"
#include "co/modulators.h"
#include "co/nonblocking.h"
#include "co/params.h"
#include "co/telemetry.h"

#include <memory>

namespace co {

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
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept CO_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept CO_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept CO_NONBLOCKING;

    // MIDI expression (audio thread): Key, Bend, Wheel, Slide (CC74), Pressure.
    void noteOn(int midiNote) noexcept CO_NONBLOCKING;
    void noteOff(int midiNote) noexcept CO_NONBLOCKING;
    void pitchBend(float semitones) noexcept CO_NONBLOCKING;
    void setModWheel(float norm01) noexcept CO_NONBLOCKING;
    void setTimbre(float norm01) noexcept CO_NONBLOCKING;
    void setAftertouch(float norm01) noexcept CO_NONBLOCKING;
    void allNotesOff() noexcept CO_NONBLOCKING;

    // Processes stereo audio in place with optional stereo sidechain for follower/ducking/Env->Morph.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept CO_NONBLOCKING;

    int latencySamples() const noexcept CO_NONBLOCKING;
    double sampleRate() const noexcept CO_NONBLOCKING;
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    const TelemetrySnapshot& telemetry() const noexcept CO_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace co
