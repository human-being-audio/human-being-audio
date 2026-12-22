// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Isotidal 12-voice additive synthesizer.
// Audio-path methods are zero-allocation, lock-free, and [[clang::nonblocking]].
#pragma once

#include "so/image.h"
#include "so/modulation.h"
#include "so/params.h"
#include "so/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <cstdint>
#include <memory>
#include <optional>

namespace so {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
    double barQuarters = 4.0;
    double barStart = 0.0;
};

// One host block may be split by MIDI events or the mono scratch buffer.
// Only the slice at offset zero starts a fresh set of meter readings.
struct OutputSlice {
    int offset = 0;
    bool mono = false;
    bool bypassed = false;
};

struct Expression {
    float pitchBend = 0.0f;             // -1..+1
    std::optional<float> masterRangeSt; // MIDI RPN can override the instrument's Bend setting.
    float modWheel = 0.0f;              // 0..1
    float pressure = 0.0f;              // 0..1
    float slide = 0.0f;                 // -1..+1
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

    // The caller holds the image alive during process().
    void setImage(const SpectralImage* image) noexcept HBA_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept HBA_NONBLOCKING;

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

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace so
