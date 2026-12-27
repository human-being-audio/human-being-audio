// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Phase Weld DSP engine: Cross-Track Acoustic Force-Field.
// Strictly zero-allocation and [[clang::nonblocking]] on every audio-thread path.
#pragma once

#include "cd/dsp_law.h"
#include "cd/field_bus.h"
#include "cd/modulation.h"
#include "cd/modulators.h"
#include "cd/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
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
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float rms = 0.0f;
    float gainReductionDb = 0.0f; // Positive dB of attenuation (>= 0.0)
    bool sounding = false;
    bool keyActive = false;
    double sampleRate = 48000.0;
    int osFactor = 2;
    int latencySamples = 2151;

    std::array<float, kBarkCount> barkMain{};      // Normalized 0..1 visual amplitude
    std::array<float, kBarkCount> barkKey{};       // Normalized 0..1 visual amplitude
    std::array<float, kBarkCount> barkGainDb{};    // Applied carve (-) / attract (+) dB per Bark band
    std::array<float, kBarkCount> barkPart{};      // Applied stereo parting intensity 0..1 per Bark band
    std::array<float, kBarkCount> barkCollision{}; // Collision pressure 0..1 per Bark band

    float rawPhaseErrDeg = 0.0f;    // Incoming Main vs Key sub phase offset (-180..+180 deg)
    float lockedPhaseErrDeg = 0.0f; // Post-servo residual phase offset converging toward 0 deg
    float subCoherence = 0.0f;      // Normalized cross-correlation 0..1
    float collisionPeak = 0.0f;

    std::array<bool, kPeerBusCount> peerActive{};
    std::array<int, kPeerBusCount> peerRole{};
    std::array<float, kPeerBusCount> peerRms{};

    std::array<float, kModCount> modOutputs{};
    std::array<float, kModCount> modPhases{};
    std::array<hba::dsp::LaneTime, kModCount> modTimes{};
    std::array<double, kModCount> modClocks{};
    std::array<float, kModSourceCount> sourceValues{};
    std::array<float, kModDestCount> playedDests{};
};

// An offline engine renders beside the session's tracks, at no track's pace: it neither sends on nor hears a Peer Bus,
// and counts none quiet, which would free a bus its track still plays on.
enum class EngineUse : std::uint8_t { track, offline };

class Engine {
  public:
    explicit Engine(EngineUse use = EngineUse::track);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) noexcept;
    Engine& operator=(Engine&&) noexcept;

    void prepare(double sampleRate, int maxBlockSize = 512);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what the effect holds of its input and keeps the notes and controllers: a host's bypass ends
    // with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setParams(const Params& params) noexcept HBA_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    void process(const float* inL, const float* inR, float* outL, float* outR, int numSamples,
                 const TransportState& transport, const MidiState& midi, const float* scL = nullptr,
                 const float* scR = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;

    // How long the output keeps sounding once the input and key fall silent, at these settings and as far as the
    // routes can move them, down to -90 dBFS from a full-scale input. Infinite where Phase Weld sounds on its own: an
    // audition scene, or a monitored key that arrives from a peer track.
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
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
};

RenderResult renderAudition(const Params& params, const ModRoutes& routes, const ModCurves& curves, AuditionScene scene,
                            double sampleRate, double bpm, int bars, int qualityOverride = -1,
                            bool monitorTrigger = false, const std::function<bool()>& shouldCancel = {});

} // namespace cd
