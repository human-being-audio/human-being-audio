// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum real-time Audio FX engine:
//  - Engine A: Reassigned 1D Wasserstein Optimal Transport ("Generalized Portamento", DAFx 2019 / 2025)
//  - Engine B: Concatenation-Driven Live UPOLS Convolution (DAFx 2026 Paper 01) with 6x6 minimum-phase corpus map
//  - Engine C: Bar-Locked Giant-FFT Time-Sculpture & Group-Delay Reordering (DAFx 2025 + DAFx 2026 Paper 02)
//  - Mode 4:   Serial Cascade (OT -> Corpus, plus OT-into-Sculpt self-morphing!)
//  - Guardrails: Exact LR4 Mono Sub Shield, Unity-Sum Transient Bypass, TPT SVF + Bilinear Tilt, True-Peak Limiter
//  - Modulation: 6 musical-time swung modulators, Env/Centroid/Flux audio followers, MIDI expression, 8 macros, 32
//  slots
#pragma once

#include "cn/modulation.h"
#include "cn/modulators.h"
#include "cn/nonblocking.h"
#include "cn/params.h"
#include "cn/sculpt.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cn {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
};

struct TelemetrySnapshot {
    static constexpr int kSpecBins = 64;
    static constexpr int kMaxTransportArcs = 18;

    struct TransportArc {
        float srcNorm = 0.0f; // 0..1 log-Hz source peak position
        float dstNorm = 0.0f; // 0..1 log-Hz destination peak position
        float curNorm = 0.0f; // 0..1 log-Hz current glided peak position
        float mass = 0.0f;    // 0..1 normalized transported mass
    };

    float peakL = 0.0f;
    float peakR = 0.0f;
    float rms = 0.0f;
    float limiterGain = 1.0f;
    float gainReductionDb = 0.0f;
    bool sounding = false;

    double bpm = 172.0;
    double sampleRate = 48000.0;
    int fftSize = 2048;
    int latencySamples = 3072;

    // Live 64-bin log-Hz spectra (0..1 normalized from -72..0 dBFS)
    std::array<float, kSpecBins> specIn{};
    std::array<float, kSpecBins> specTarget{};
    std::array<float, kSpecBins> specOut{};

    // Real-time Optimal Transport geodesic arcs (top mass flows)
    std::array<TransportArc, kMaxTransportArcs> arcs{};
    int arcCount = 0;

    // Live 2D Concatenative Corpus Map state
    float corpusManualX = 0.48f;
    float corpusManualY = 0.32f;
    float corpusTrackedX = 0.5f;
    float corpusTrackedY = 0.3f;
    float corpusEffX = 0.48f;
    float corpusEffY = 0.32f;
    std::array<float, kCorpusCellCount> cellWeights{};
    std::array<float, kCorpusWavePreview> kernelWave{};
    std::array<float, kSpecBins> kernelMag{};

    // Giant-FFT Sculpt playback & capture ring status
    bool hasSculpt = false;
    float playheadNorm = 0.0f;
    float captureFillNorm = 0.0f;
    float phraseMs = 2790.0f;
    int sculptFftSize = 0;

    // Producer guardrail live readouts
    float subCorr = 1.0f;
    float subEnergy = 0.0f;
    float transientActivity = 0.0f;

    // Live audio-reactive & modulation state for honest UI live dots & source glow
    float envFollow = 0.0f;
    float centroidFollow = 0.5f;
    float fluxFollow = 0.0f;
    int midiNote = 45; // Active MIDI pitch target (default A2)
    bool midiGate = false;

    std::array<float, kModCount> modPhases{};
    std::array<float, kModSourceCount> sourceValues{};
    std::array<float, kModDestCount> playedDests{};
};

using RenderCancelFn = std::function<bool()>;

// What a Sculpt phrase is rendered with. These parameters act only when a sculpture is rendered, not per
// sample, so of the modulation sources only the macros reach them (an LFO can't re-render a phrase). The
// plug-in and the offline renderer both bake from this, so a macro on Warp moves the sound in both.
struct SculptBake {
    SculptMode mode = SculptMode::groupDelay;
    double delayWarp = 0.0;
    double echoRate = 4.0;
    double sculptSpread = 0.0;
    double sculptAmpWeight = 0.5;

    // Whether rendering with `other` would sound the same: a change below 1/1000 of a unit isn't worth a render.
    bool sameAs(const SculptBake& other) const noexcept;
};

SculptBake sculptBakeAtMacros(const Params& params, const ModRoutes& routes) noexcept;

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Off-audio-thread preparation: configures FFT size (1024 or 2048), builds all 8 minimum-phase
    // built-in corpus worlds, allocates capture ring and exact delay lines.
    void prepare(double sampleRate, int maxBlockSize, int fftSize = 2048);
    void reset() noexcept HBA_NONBLOCKING;

    // MIDI expression & pitch-targeted internal Optimal Transport bank
    void noteOn(int midiNote, float velocity) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote) noexcept HBA_NONBLOCKING;
    void setPitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;

    // Lock-free publishing from worker/UI thread (uses hba::dsp::SampleExchange — zero audio-thread alloc/free!)
    void publishSculpt(SculptHandle handle);
    void publishUserCorpus(CorpusHandle handle);
    void clearUserCorpus();
    void publishCaptureB(CaptureBHandle handle);

    // Captures a snapshot of the live internal spectrum right now into Capture B (callable from UI thread / trigger)
    void triggerCaptureB() noexcept HBA_NONBLOCKING;

    // Copies the last `numSamples` stereo samples out of the live capture ring for Giant-FFT worker processing.
    // Call from UI/worker thread only (not real-time path).
    bool copyCaptureRing(int numSamples, std::vector<float>& outL, std::vector<float>& outR) const;

    // Real-time zero-allocation audio processing. `scLeft`/`scRight` may be nullptr if sidechain bus is absent.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    int fftSize() const noexcept HBA_NONBLOCKING;
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // Synthesizes a built-in audition stem offline (exact same stems used in real-time AuditionLoop).
    static void renderAuditionStem(AuditionLoop loop, double sampleRate, double bpm, int numSamples,
                                   std::vector<float>& outL, std::vector<float>& outR);

    // Offline renderer (for cn-render CLI, macro_audit.py, preset fingerprints, and drag-out WAV export).
    static bool renderOffline(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate,
                              double bpm, int bars, const float* inLeft, const float* inRight, int inLen,
                              const float* scLeft, const float* scRight, int scLen, const SculptBuffer* sculptBuf,
                              const CorpusBank* userCorpus, std::vector<float>& outLeft, std::vector<float>& outRight,
                              AuditionLoop fallbackLoop = AuditionLoop::neuroBass,
                              const RenderCancelFn& cancelled = {});

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cn
