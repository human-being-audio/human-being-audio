// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Skewline real-time engine: Giant-FFT capture & transform pipeline, live LR4 Sub Pivot
// mono-safe crossover, Tilt EQ, Scrub playback, Motion lanes, 32-slot ModMatrix and lookahead limiter.
// Pure C++20, no JUCE, no threads, no I/O. Engine::process is [[clang::nonblocking]].
#pragma once

#include "sk/giant_fft.h"
#include "sk/modulation.h"
#include "sk/modulators.h"
#include "sk/params.h"
#include "sk/telemetry.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/transport_run.h>

#include <cstdint>
#include <memory>

namespace sk {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
    double barQuarters = 4.0;
    double barStart = 0.0;
    // How long the host's whole block is, which the plug-in may play in slices (hba/dsp/transport_run.h).
    double blockSeconds = hba::dsp::TransportRun::kLongestBlockSeconds;
};

struct TransformJob {
    int captureSamples = 0;
    std::uint64_t generation = 0;
    TransformSettings settings{};
    std::vector<float> inL;
    std::vector<float> inR;
    std::vector<float> outL;
    std::vector<float> outR;
    FieldReport report{};
};

class Engine {
  public:
    static constexpr int kControlInterval = 8;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Allocates all capture, playback, Giant-FFT and limiter buffers. Call outside the audio thread.
    void prepare(double sampleRate, int maxBlockSize, int maxFftSize = 131072);
    void reset() noexcept HBA_NONBLOCKING;
    void clearAudio() noexcept HBA_NONBLOCKING;

    // Live DAW mode delegates Giant-FFT execution to a background worker thread so 64-sample callbacks
    // stay strictly real-time. Offline / render / test mode runs synchronously with zero stale frames.
    void setWorkerMode(bool asyncWorker) noexcept HBA_NONBLOCKING;

    // Worker-thread API (never call concurrently on the audio thread with itself; lock-free handoff).
    bool fetchTransformJob(TransformJob& job) noexcept HBA_NONBLOCKING;
    void publishTransformResult(const TransformJob& job) noexcept HBA_NONBLOCKING;
    // Safe to request from the editor. The audio thread takes the request at its next block.
    void triggerRecapture() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    void noteOn(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    int maxFftSize() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;

    double tailSeconds(bool freeze = false) const noexcept;
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // When a beat window exceeds Quality, halve to the largest subdivision that fits.
    static int captureSamplesFor(int captureLenChoice, double bpm, double sampleRate, int padMode, int maxFftSize,
                                 double barQuarters = 4.0) noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Standalone helper executed by PluginProcessor's worker thread (or directly in tests).
void executeTransformJob(GroupDelayTransformer& transformer, TransformJob& job) noexcept HBA_NONBLOCKING;

} // namespace sk
