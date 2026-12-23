// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Nitride real-time 12-voice polyphonic Wavetable / Thru-Zero FM & Dual Nonlinear-Filter Engine.
// Audio-path methods are zero-allocation, lock-free, and [[clang::nonblocking]].
#pragma once

#include "hl/filter_law.h"
#include "hl/modulation.h"
#include "hl/params.h"
#include "hl/shaper_law.h"
#include "hl/telemetry.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/tuning.h>

#include <cstdint>
#include <memory>

namespace hl {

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
    bool sustain = false;
};

class Engine {
  public:
    Engine();
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Every studio engine prepares with the host's rate and its largest block. Nitride sizes nothing by the block:
    // it works in fixed control chunks whatever length process() is given.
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

    // Low-friction mouse audition directly from the Hero Optical Prism.
    void setTouchPlayState(bool active, int midiNote, int chordMode = 0) noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept HBA_NONBLOCKING;

    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // Direct DSP test hooks for PictureTruthTests (measures exact voice filter & shaper instances; offline only).
    static double measureFilterBlock(const FilterSpec& f1, const FilterSpec& f2, FilterRouting routing, double balance,
                                     double sampleRate, const double* in, double* out, int numSamples);
    // What the Strike and Space pictures draw, played by the engine's own DSP (offline only).
    // The Strike burst of a key at pitchHz and full velocity, from the note's first sample, before its level and
    // the filters.
    static void measureStrikeBlock(StrikeMode mode, double tone, double decayMs, double pitchHz, double sampleRate,
                                   float* out, int numSamples) noexcept HBA_NONBLOCKING;
    // The echo's wet answer, at full mix, to a click of 1.0 in both channels at the first sample.
    static void measureEchoBlock(const Params& params, double bpm, double sampleRate, float* left, float* right,
                                 int numSamples);
    static double measureShaperBlock(DriveMode mode, double drive, const double* in, double* out,
                                     int numSamples) noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hl
