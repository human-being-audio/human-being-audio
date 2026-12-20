// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Tessera polyphonic 2D Voronoi timbre-terrain granular & extrema-locked synthesizer engine.
// Zero-allocation and [[clang::nonblocking]] clean on all audio-path methods.
#pragma once

#include "ts/modulation.h"
#include "ts/params.h"
#include "ts/telemetry.h"
#include "ts/terrain.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/sample_exchange.h>
#include <hba/dsp/tuning.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace ts {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
};

struct Expression {
    float pitchBend = 0.0f; // -1..+1
    float modWheel = 0.0f;  // 0..1 (CC1)
    float slide = 0.0f;     // -1..+1 (CC74)
    float pressure = 0.0f;  // 0..1 (Channel aftertouch)
    bool sustain = false;   // CC64
};

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;

    // Message-thread / background-thread configuration.
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING;
    const hba::dsp::TuningTable& tuning() const noexcept HBA_NONBLOCKING;
    void setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING; // 0 = follow Quality param
    static constexpr int latencyForOversampling(int factor) noexcept {
        return factor <= 1 ? 0 : (factor == 2 ? 8 : 10);
    }
    int latencySamples() const noexcept;

    // Wait-free user sample terrain swap (prepare on worker/message thread, publish atomically).
    Terrain& writableUserTerrain() noexcept { return userTerrainExchange_.writable(); }
    void publishUserTerrain() noexcept { userTerrainExchange_.publish(); }

    // Read-only terrain snapshots for the UI (built-in sources or active user sample).
    const Terrain& builtInTerrain(SourceKind kind) const noexcept;
    const Terrain& activeUserTerrain() const noexcept { return userTerrainExchange_.current(); }

    // MIDI & per-voice MPE events (audio thread, zero-allocation).
    void noteOn(int midiNote, float velocity, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel = 1, float releaseVelocity = 0.0f) noexcept HBA_NONBLOCKING;
    void setSustain(bool down, int member = 0) noexcept HBA_NONBLOCKING;
    void allNotesOff(int member = 0) noexcept HBA_NONBLOCKING;
    void setChannelPitchBend(int channel, float normBend) noexcept HBA_NONBLOCKING;
    void setChannelSlide(int channel, float normSlide) noexcept HBA_NONBLOCKING;
    void setChannelPressure(int channel, float pressure) noexcept HBA_NONBLOCKING;
    void clearNotePressures(int member = 0) noexcept HBA_NONBLOCKING;
    void clearMemberExpression() noexcept HBA_NONBLOCKING;
    void setNotePressure(int midiNote, float pressure, int member = 0) noexcept HBA_NONBLOCKING;
    void setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING;
    void setMpeEnabled(bool enabled) noexcept HBA_NONBLOCKING;

    // Mouse-playable direct Voronoi Touch & Hold Chord audition (lock-free atomic from UI -> audio thread).
    // chordMode: 0 = Single Note, 1 = Open 5th, 2 = Min 9, 3 = Maj 7.
    void setTouchPlayState(bool active, float x, float y, int midiNote = 48, int chordMode = 0) noexcept;

    // Audio-thread block render (stereo out, 0-sample latency).
    void process(const Params& params, const Transport& transport, const Expression& expr, float* outL, float* outR,
                 int numSamples, TelemetrySnapshot* telemetry = nullptr) noexcept HBA_NONBLOCKING;

    // Measured release + Halo decay tail length in seconds (covers -90 dBFS).
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    double sampleRate() const noexcept { return sampleRate_; }

    // Diagnostic probe: measures Filter frequency response directly through hba::dsp::Filter.
    double probeFilterMagnitude(const Params& params, double hz) const noexcept;

  private:
    struct Impl;
    struct BuiltInBank;
    static std::shared_ptr<const BuiltInBank> acquireBuiltInBank(double sampleRate);
    std::unique_ptr<Impl> impl_;
    std::shared_ptr<const BuiltInBank> builtIns_;
    const std::array<Terrain, kBuiltInSourceCount>* builtInPtr_ = nullptr;
    hba::dsp::SampleExchange<Terrain> userTerrainExchange_{};
    double sampleRate_ = 48000.0;

    std::atomic<bool> touchActive_{false};
    std::atomic<float> touchX_{0.42f};
    std::atomic<float> touchY_{0.45f};
    std::atomic<int> touchNote_{48};
    std::atomic<int> touchChord_{0};
};

} // namespace ts
