// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Wakefield real-time engine: Motion lanes, 32-slot ModMatrix, kinetic Mach-wake trajectory synthesis,
// lock-free GPU batch handoff, LR4 Sub Pivot + Tilt EQ, and look-ahead safety limiter.
// Pure C++20, no JUCE, no threads, no I/O. Engine::process is [[clang::nonblocking]].
#pragma once

#include "wk/modulation.h"
#include "wk/modulators.h"
#include "wk/params.h"
#include "wk/telemetry.h"
#include "wk/wavefield_math.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/transport_run.h>

#include <array>
#include <cstdint>
#include <memory>

namespace wk {

struct Transport {
    double bpm = 128.0;
    double ppq = 0.0;
    bool playing = false;
    double barQuarters = 4.0;
    double barStart = 0.0;
    double blockSeconds = hba::dsp::TransportRun::kLongestBlockSeconds;
};

struct BatchJob {
    int count = kGpuBatchSize;
    int gridN = 128;
    bool clearBefore = false;
    std::uint64_t generation = 0;
    std::uint64_t seq = 0;
    std::array<StepParams, kGpuBatchSize> params{};
    std::array<float, kGpuBatchSize> outL{};
    std::array<float, kGpuBatchSize> outR{};
    std::array<std::int8_t, kVisGridSize * kVisGridSize> visField{};
    ComputeBackend backend = ComputeBackend::cpu;
    float gpuBlockUs = 0.0f;
};

enum class ExecutionMode : std::uint8_t {
    syncCpu = 0,     // Deterministic synchronous CPU solver (tests, RTSan, CLI offline fallback)
    asyncWorker = 1, // Lock-free SPSC handoff to background GPU worker thread (live DAW)
    externalPump = 2 // Synchronous handoff pumped by PluginProcessor on GPU (offline DAW bounce)
};

class Engine {
  public:
    static constexpr int kControlInterval = 8;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize, int gridN = 128);
    void reset() noexcept HBA_NONBLOCKING;
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setExecutionMode(ExecutionMode mode) noexcept HBA_NONBLOCKING;
    void setBackendInfo(ComputeBackend backend) noexcept HBA_NONBLOCKING;

    // Lock-free batch handoff for PluginProcessor's GPU worker (and synchronous offline GPU pump).
    bool fetchBatchJob(BatchJob& job) noexcept HBA_NONBLOCKING;
    void publishBatchResult(const BatchJob& job) noexcept HBA_NONBLOCKING;

    // Editor actions (taken on audio thread at next block).
    void triggerStrike(float amplitude = 1.6f) noexcept HBA_NONBLOCKING;
    void triggerDamp() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    void noteOn(int midiNote, float velocity = 1.0f) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    int gridN() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // Shared parameter -> physical PDE mapping so tests & UI stay aligned with Engine.
    static StepParams buildBaseStepParams(const Params& played, int gridN, double sampleRate, float keyRatio,
                                          float envWarp, float floquetPhase) noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace wk
