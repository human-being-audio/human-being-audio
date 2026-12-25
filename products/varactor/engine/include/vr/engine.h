// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor real-time 12-voice West Coast Complex-Oscillator, CdS Vactrol LPG, Diode-Acid & Polymetric Seq Engine.
// Audio-path methods are zero-allocation, lock-free, and [[clang::nonblocking]].
#pragma once

#include "vr/dsp_law.h"
#include "vr/modulation.h"
#include "vr/params.h"
#include "vr/sequencer.h"
#include "vr/telemetry.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/transport_run.h>

#include <cstdint>
#include <memory>

namespace vr {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
    // How long the host's whole block is, which the plug-in may play in slices (hba/dsp/transport_run.h).
    double blockSeconds = hba::dsp::TransportRun::kLongestBlockSeconds;
};

struct Expression {
    float pitchBend = 0.0f;    // -1..+1 (matrix ModSource::bend & fallback master bend)
    float masterBendSt = 0.0f; // Exact master pitch bend in semitones when hasMasterBendSt is true
    bool hasMasterBendSt = false;
    float modWheel = 0.0f; // 0..1
    float pressure = 0.0f; // 0..1
    float slide = 0.0f;    // -1..+1
    bool sustain = false;
};

class Engine {
  public:
    Engine();
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;

    void setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING;
    static int latencyForOversampling(int factor) noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setSequence(const SeqPattern& seq) noexcept HBA_NONBLOCKING;
    // Synchronize current block parameters (seqMode, seqLatch, voiceMode) before sample-0 MIDI dispatch.
    void syncParams(const Params& params) noexcept HBA_NONBLOCKING;
    void resetExpression() noexcept HBA_NONBLOCKING;

    void noteOn(int midiNote, float velocity, int memberChannel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int memberChannel = 1, float releaseVelocity = 0.0f) noexcept HBA_NONBLOCKING;
    void setSustain(bool down, int member = 0) noexcept HBA_NONBLOCKING;
    void allNotesOff(int member = 0) noexcept HBA_NONBLOCKING;

    // Manual West Coast vactrol LED ping (triggered by clicking the glowing Photocell Halo Ring).
    void triggerPing(float strength = 1.0f) noexcept HBA_NONBLOCKING;

    // Per-MPE-member-channel pitch bend in semitones, pressure in [0, 1], slide in [-1, 1], and poly aftertouch.
    void setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING;
    void setChannelSlide(int channel, float normMinus1To1) noexcept HBA_NONBLOCKING;
    void setNotePressure(int midiNote, float norm01, int member = 0) noexcept HBA_NONBLOCKING;
    void clearNotePressures(int member = 0) noexcept HBA_NONBLOCKING;

    // Low-friction mouse audition directly from the 3D Wavefolder Pleat Stage.
    void setTouchPlayState(bool active, int midiNote, int chordMode = 0) noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept HBA_NONBLOCKING;

    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // Direct DSP test hooks for TruthTests (measures exact voice DSP instances; offline only).
    static void measureAcidFilterBlock(AcidModel model, double cutoffHz, double res, double drive, double sampleRate,
                                       const double* in, double* out, int numSamples);
    static void measureLpgBlock(LpgMode mode, double baseCutoffHz, double res, double conductance, double sampleRate,
                                const double* in, double* out, int numSamples);
    static void measureWavefolderBlock(FoldModel model, double foldAmount, double foldSym, double sampleRate,
                                       const double* in, double* out, int numSamples);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vr
