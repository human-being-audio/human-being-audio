// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Orbit Tension's DSP engine: 4-node reconfigurable cross-feedback modulation, nonlinear resonance,
// and live audio-morphing space processor with eight hardware-derived node engines, four DP/4
// routing topologies, saturating cross-feedback loops guarded by a PassiveEnergyTank, LR4 Mono
// Sub Shield, 23-model Post Filter + 1 kHz bilinear Tilt, input/sidechain follower with Env->Morph
// and Ducking, safety Limiter, and 32-route modulation matrix with four Motion modulators.
// Pure C++20, zero-allocation on the audio path, [[clang::nonblocking]] verified.
#pragma once

#include "co/field_law.h"
#include "co/modulation.h"
#include "co/modulators.h"
#include "co/params.h"
#include "co/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstddef>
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
    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 2);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what the effect holds of its input and keeps the notes and controllers: a host's bypass ends
    // with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    // MIDI expression (audio thread): Key, Bend, Wheel, Slide (CC74), Pressure.
    void noteOn(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    // Processes stereo audio in place with optional stereo sidechain for follower/ducking/Env->Morph.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    int oversamplingFactor() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;
    // How long it sounds once its input stops, at any point of the routes' travel: infinite where a loop, a filter or
    // Freeze holds it. Reads the last block's tempo and, of the parameters, only kTailParams.
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    double lastBpm() const noexcept HBA_NONBLOCKING;
    static constexpr auto kTailParams = [] {
        constexpr std::array fields{NodeField::engine, NodeField::rate,     NodeField::depth,
                                    NodeField::spread, NodeField::feedback, NodeField::level};
        std::array<ParamId, 12 + kNodeCount * fields.size()> ids{
            ParamId::freeze,      ParamId::topology,     ParamId::morph,     ParamId::swirl,
            ParamId::tempoSync,   ParamId::fbBtoA,       ParamId::fbDtoC,    ParamId::fbSpiral,
            ParamId::filterModel, ParamId::filterCutoff, ParamId::filterRes, ParamId::filterShape};
        std::size_t next = 12;
        for (int n = 0; n < kNodeCount; ++n)
            for (const auto field : fields)
                ids[next++] = nodeParam(n, field);
        return ids;
    }();
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace co
