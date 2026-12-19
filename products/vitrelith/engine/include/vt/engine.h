// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Vitrelith real-time 12-voice polyphonic Physical-Modeling, VPM & Formant-Exciter Synthesizer Engine.
// Audio-path methods are zero-allocation, lock-free, and [[clang::nonblocking]].
#pragma once

#include "vt/formant_law.h"
#include "vt/modulation.h"
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/tuning.h>
#include "vt/params.h"
#include "vt/resonator_law.h"
#include "vt/telemetry.h"

#include <cstdint>
#include <memory>

namespace vt {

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

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;

    void setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING;
    static int latencyForOversampling(int factor) noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setFreeCurves(const FreeCurves& curves) noexcept HBA_NONBLOCKING;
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

    // Low-friction mouse audition directly from the 3D Acoustic Resonance Chamber.
    void setTouchPlayState(bool active, int midiNote, int chordMode = 0) noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept HBA_NONBLOCKING;

    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // Direct DSP test hooks for PictureTruthTests (measures exact voice DSP instances; offline only).
    static double measureFormantFilterBlock(const FormantSpec& form, const PostFilterSpec& filt, double sampleRate,
                                            const double* in, double* out, int numSamples);
    static double measureModalBlock(const ModalSpec& spec, double sampleRate, const double* in, double* out,
                                    int numSamples);
    static double measureStageShaperBlock(double drive01, const double* in, double* out,
                                          int numSamples) noexcept HBA_NONBLOCKING;
    static double measureWaveguideFundamentalHz(WaveguideModel model, double targetHz, double sampleRate,
                                                double decaySec, double damp01, double disp01);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vt
