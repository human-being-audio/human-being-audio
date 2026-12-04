// SPDX-License-Identifier: AGPL-3.0-or-later
// Conduit DSP engine: Cross-Track Acoustic Force-Field.
//   - 24-Band Bark Spectral Collision Engine (4x Hann^2 COLA STFT, 1024/2048-pt)
//   - Stereo-Azimuth Spectral Parting (quadrature energy-conserving Mid->Side rotation)
//   - Bipolar Repel / Attract Sympathetic Magnet + Delta Listen
//   - 0-Degree Adaptive Kick-Sub Phase-Lock Servo (4+4 Bilinear Elliptic Hilbert rotator)
//   - 3-Way Fuzzy STN Structural Weighting + Unity-Sum Transient Punch + Body Glue
//   - HIIR 1x/2x/4x Matched ADAA2 Saturation + Exact Bilinear LR4/SVF/Tilt + 4x TP Limiter
//   - Lock-Free In-Process Multi-Track Peer Field Bus (Peer 1..4)
// Strictly zero-allocation and [[clang::nonblocking]] on every audio-thread path.
#pragma once

#include "cd/dsp_law.h"
#include "cd/field_bus.h"
#include "cd/modulation.h"
#include "cd/modulators.h"
#include "cd/nonblocking.h"
#include "cd/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transient_split.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace cd {

struct TransportState {
    double bpm = 128.0;
    double ppq = 0.0;
    bool playing = false;
    bool hasPpq = false;
};

struct MidiState {
    float wheel = 0.0f;
    float pressure = 0.0f;
    int lastNote = 60;
    bool gate = false;
    bool noteOn = false;
};

struct EngineTelemetry {
    float inPeakL = 0.0f;
    float inPeakR = 0.0f;
    float keyPeakL = 0.0f;
    float keyPeakR = 0.0f;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float rms = 0.0f;
    float gainReductionDb = 0.0f; // Positive dB of attenuation (>= 0.0)
    bool sounding = false;
    bool keyActive = false;
    double bpm = 128.0;
    double sampleRate = 48000.0;
    int osFactor = 2;
    int latencySamples = 2151;

    // 24-Band Bark Acoustic Force-Field telemetry
    std::array<float, kBarkCount> barkMain{};      // Normalized 0..1 visual amplitude
    std::array<float, kBarkCount> barkKey{};       // Normalized 0..1 visual amplitude
    std::array<float, kBarkCount> barkGainDb{};    // Applied carve (-) / attract (+) dB per Bark band
    std::array<float, kBarkCount> barkPart{};      // Applied stereo parting intensity 0..1 per Bark band
    std::array<float, kBarkCount> barkCollision{}; // Collision pressure 0..1 per Bark band

    // 0-Degree Sub Phase Servo & Detector telemetry
    float rawPhaseErrDeg = 0.0f;    // Incoming Main vs Key sub phase offset (-180..+180 deg)
    float lockedPhaseErrDeg = 0.0f; // Post-servo residual phase offset converging toward 0 deg
    float appliedPhaseDeg = 0.0f;   // Actual phase rotation applied by servo + manual trim
    float subCoherence = 0.0f;      // Normalized cross-correlation 0..1
    float subDuckDb = 0.0f;         // Positive dB of sub ducking applied
    float keyEnv = 0.0f;
    float collisionPeak = 0.0f;
    float centroid = 0.0f;
    float flux = 0.0f;

    // Live Multi-Track Field Bus Peer states
    std::array<bool, kPeerBusCount> peerActive{};
    std::array<int, kPeerBusCount> peerRole{};
    std::array<float, kPeerBusCount> peerRms{};

    // Unified Studio Kit modulator telemetry
    std::array<float, kModCount> modOutputs{};
    std::array<float, kModCount> modPhases{};
    std::array<hba::dsp::LaneTime, kModCount> modTimes{};
    std::array<double, kModCount> modClocks{};
    std::array<float, kModSourceCount> sourceValues{};
    std::array<float, kModDestCount> playedDests{};
};

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) noexcept;
    Engine& operator=(Engine&&) noexcept;

    void prepare(double sampleRate, int maxBlockSize = 512);
    void reset() noexcept HBA_NONBLOCKING;

    void setParams(const Params& params) noexcept HBA_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    void process(const float* inL, const float* inR, float* outL, float* outR, int numSamples,
                 const TransportState& transport, const MidiState& midi, const float* scL = nullptr,
                 const float* scR = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;
    const EngineTelemetry& telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Offline WAV / test bench renderer using built-in paired audition scenes.
struct RenderResult {
    std::vector<float> left;
    std::vector<float> right;
    EngineTelemetry lastTelemetry{};
};

RenderResult renderAudition(const Params& params, const ModRoutes& routes, const ModCurves& curves, AuditionScene scene,
                            double sampleRate, double bpm, int bars, int qualityOverride = -1,
                            bool monitorTrigger = false, const std::function<bool()>& shouldCancel = {});

} // namespace cd
