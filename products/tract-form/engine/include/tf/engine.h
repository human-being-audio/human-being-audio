// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Tract Form polyphonic formant synthesizer.
// Audio-path methods are zero-allocation, lock-free, and [[clang::nonblocking]].
#pragma once

#include "tf/filter_law.h"
#include "tf/modulation.h"
#include "tf/params.h"
#include "tf/shaper_law.h"
#include "tf/telemetry.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/transport_run.h>

#include <cstdint>
#include <memory>

namespace tf {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
    double barQuarters = 4.0;
    double barStart = 0.0;
    // How long the host's whole block is, which the plug-in may play in slices (hba/dsp/transport_run.h).
    double blockSeconds = hba::dsp::TransportRun::kLongestBlockSeconds;
};

// One host block may be split by MIDI events or the mono scratch buffer.
// Only the slice at offset zero starts a fresh set of meter readings.
struct OutputSlice {
    int offset = 0;
    bool mono = false;
    bool bypassed = false;
    // Slice-relative inputs may alias the corresponding outputs.
    const float* scL = nullptr;
    const float* scR = nullptr;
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

    // The dry audition, for tests and tf-render: the voices summed at the output level, with no Space (Ensemble,
    // Phaser, Crystal Echo) and no limiter. Not a parameter, so no host, preset or session can reach it.
    void setDryAudition(bool dry) noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setFseq(const Fseq& fseq) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept HBA_NONBLOCKING;

    // Select the voice allocator before the first MIDI event in a host block.
    void prepareInput(const Params& params, const Transport& transport) noexcept HBA_NONBLOCKING;
    void noteOn(int midiNote, float velocity, int memberChannel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int memberChannel = 1, float releaseVelocity = 0.0f) noexcept HBA_NONBLOCKING;
    void allNotesOff(int member = 0) noexcept HBA_NONBLOCKING;
    void setSustain(bool down, int member = 0) noexcept HBA_NONBLOCKING;

    // Per-MPE-member-channel pitch bend in semitones, pressure in [0, 1], slide in [-1, 1], and poly aftertouch.
    void clearMemberExpression() noexcept HBA_NONBLOCKING;
    void setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING;
    void setChannelSlide(int channel, float normMinus1To1) noexcept HBA_NONBLOCKING;
    void setNotePressure(int midiNote, float norm01, int member = 0) noexcept HBA_NONBLOCKING;
    void clearNotePressures(int member = 0) noexcept HBA_NONBLOCKING;

    // Low-friction mouse audition directly from the oscillator stage.
    void setTouchPlayState(bool active, int midiNote, int chordMode = 0) noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples, OutputSlice slice = {}) noexcept HBA_NONBLOCKING;

    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // Direct DSP test hooks for PictureTruthTests (measures exact voice filter & shaper instances; offline only).
    static double measureFilterBlock(const FilterSpec& f1, const FilterSpec& f2, FilterRouting routing, double balance,
                                     double sampleRate, const double* in, double* out, int numSamples);
    static double measureShaperBlock(DriveMode mode, double drive, const double* in, double* out,
                                     int numSamples) noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tf
