// SPDX-License-Identifier: AGPL-3.0-or-later
// Halide real-time 12-voice polyphonic Wavetable / Thru-Zero FM & Dual Nonlinear-Filter Engine.
// Audio-path methods are zero-allocation, lock-free, and [[clang::nonblocking]].
#pragma once

#include "hl/filter_law.h"
#include "hl/modulation.h"
#include "hl/nonblocking.h"
#include "hl/params.h"
#include "hl/shaper_law.h"
#include "hl/telemetry.h"

#include <cstdint>
#include <memory>

namespace hl {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
};

struct Expression {
    float pitchBend = 0.0f;      // -1..+1 (matrix ModSource::bend & fallback master bend)
    float masterBendSt = 0.0f;   // Exact master pitch bend in semitones when hasMasterBendSt is true
    bool hasMasterBendSt = false;
    float modWheel = 0.0f;       // 0..1
    float pressure = 0.0f;       // 0..1
    float slide = 0.0f;          // -1..+1
    bool sustain = false;
};

class Engine {
  public:
    Engine();
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HL_NONBLOCKING;

    void setOversamplingOverride(int factor) noexcept HL_NONBLOCKING;
    static int latencyForOversampling(int factor) noexcept HL_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HL_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HL_NONBLOCKING;
    void setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept HL_NONBLOCKING;

    void noteOn(int midiNote, float velocity, int memberChannel = 1) noexcept HL_NONBLOCKING;
    void noteOff(int midiNote, int memberChannel = 1) noexcept HL_NONBLOCKING;
    void allNotesOff() noexcept HL_NONBLOCKING;

    // Per-MPE-member-channel pitch bend in semitones, pressure in [0, 1], slide in [-1, 1], and poly aftertouch.
    void setMemberBendRange(float semitones) noexcept HL_NONBLOCKING;
    void setChannelPitchBend(int channel, float semitones) noexcept HL_NONBLOCKING;
    void setChannelPressure(int channel, float norm01) noexcept HL_NONBLOCKING;
    void setChannelSlide(int channel, float normMinus1To1) noexcept HL_NONBLOCKING;
    void setNotePressure(int midiNote, float norm01) noexcept HL_NONBLOCKING;
    void clearNotePressures() noexcept HL_NONBLOCKING;

    // Low-friction mouse audition directly from the Hero Optical Prism.
    void setTouchPlayState(bool active, float xNorm, float yNorm, int midiNote, int chordMode = 0) noexcept
        HL_NONBLOCKING;

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept HL_NONBLOCKING;

    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HL_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HL_NONBLOCKING;

    // Direct DSP test hooks for PictureTruthTests (measures exact voice filter & shaper instances; offline only).
    static double measureFilterBlock(const FilterSpec& f1, const FilterSpec& f2, FilterRouting routing, double balance,
                                     double sampleRate, const double* in, double* out, int numSamples);
    static double measureShaperBlock(DriveMode mode, double drive, const double* in, double* out,
                                     int numSamples) noexcept HL_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hl
