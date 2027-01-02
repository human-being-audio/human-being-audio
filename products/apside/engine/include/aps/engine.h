// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Apside real-time 12-voice polyphonic 4D Driven Limit-Cycle & Neural Jawari Curved-Bridge Engine.
// Audio-path methods are zero-allocation, lock-free, and [[clang::nonblocking]].
#pragma once

#include "aps/filter_law.h"
#include "aps/modulation.h"
#include "aps/params.h"
#include "aps/telemetry.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/tuning.h>

#include <array>
#include <cstdint>
#include <memory>

namespace aps {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
};

struct Expression {
    float pitchBend = 0.0f;    // -1..+1 (matrix ModSource::bend & fallback master bend)
    float masterBendSt = 0.0f; // Exact master pitch bend in semitones when hasMasterBendSt is true
    bool hasMasterBendSt = false;
    float modWheel = 0.0f; // 0..1
    float pressure = 0.0f; // 0..1
    float slide = 0.0f;    // -1..+1
};

struct ProcessExtra {
    bool bypassed = false;
    const float* sidechainL = nullptr;
    const float* sidechainR = nullptr;
};

class Engine {
  public:
    Engine();
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Sizes buffers for `sampleRate`; works in fixed control chunks for any block length passed to process().
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;

    void setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING;
    static int latencyForOversampling(int factor) noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept HBA_NONBLOCKING;
    void setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING;
    const hba::dsp::TuningTable& tuning() const noexcept HBA_NONBLOCKING;

    void noteOn(int midiNote, float velocity, int memberChannel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int memberChannel = 1, float releaseVelocity = 0.0f) noexcept HBA_NONBLOCKING;
    void setSustain(bool down, int member = 0) noexcept HBA_NONBLOCKING;
    void allNotesOff(int member = 0) noexcept HBA_NONBLOCKING;

    // Per-MPE-member-channel pitch bend in semitones, pressure in [0, 1], slide in [-1, 1], and poly aftertouch.
    void setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING;
    void setChannelSlide(int channel, float normMinus1To1) noexcept HBA_NONBLOCKING;
    void setNotePressure(int midiNote, float norm01, int member = 0) noexcept HBA_NONBLOCKING;
    void clearNotePressures(int member = 0) noexcept HBA_NONBLOCKING;
    void clearMemberExpression() noexcept HBA_NONBLOCKING;

    // Low-friction audition directly from the Hero Phase Portrait.
    void setTouchPlayState(bool active, int midiNote, int chordMode = 0) noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples, ProcessExtra extra = {}) noexcept HBA_NONBLOCKING;

    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // Direct DSP hooks for TruthTests & UI displays (offline / display thread only).
    static void measureToneFilterBlock(ToneModel model, double cutoffHz, double res01, double sampleRate,
                                       const double* in, double* out, int numSamples);
    static void measureMonoCrossoverBlock(double splitHz, double sampleRate, const double* in, double* lowOut,
                                          double* highOut, int numSamples);
    static void measureJawariBlock(float press, float curve, float yield, float recoil, float recoilHz, float span01,
                                   float drive01, double sampleRate, const float* in, float* out, int numSamples);
    static void measureEchoBlock(const Params& params, double bpm, double sampleRate, float* left, float* right,
                                 int numSamples);
    // Samples one resting limit-cycle orbit trace for idle UI display when no note is playing.
    static void sampleRestingOrbit(int speciesIdx, float pinch, float bifurcate, float torus,
                                   std::array<float, kTelemetryOrbitPts>& x1, std::array<float, kTelemetryOrbitPts>& x2,
                                   std::array<float, kTelemetryOrbitPts>& x3,
                                   std::array<float, kTelemetryOrbitPts>& x4);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace aps
