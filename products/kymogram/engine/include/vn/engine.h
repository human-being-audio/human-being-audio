// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kymogram's twelve voices: each reads its source through the converter (clock, interpolation, bits, output filter,
// preamp), loops its window, runs its own z-plane filter and function generators, and the sum passes through the
// bus drive, ensemble, dub delay, shimmer room and limiter. Audio-path methods allocate nothing and never block.
#pragma once

#include "vn/dac_law.h"
#include "vn/modulation.h"
#include "vn/params.h"
#include "vn/sample.h"
#include "vn/telemetry.h"
#include "vn/zplane_law.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/tuning.h>

#include <cstdint>
#include <memory>

namespace vn {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
};

struct Expression {
    float pitchBend = 0.0f;    // -1..+1 (the matrix's Bend, and the master bend when no exact value is given)
    float masterBendSt = 0.0f; // the master bend in semitones, when hasMasterBendSt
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

    void setNonRealtime(bool offline) noexcept HBA_NONBLOCKING;
    void setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING;
    static int latencyForOversampling(int factor) noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING;
    const hba::dsp::TuningTable& tuning() const noexcept HBA_NONBLOCKING;
    // What a note reads when it starts or ends: the voice and glide modes, Play Mode, Slice Keys and Choke. process()
    // takes them from its own params, so call this before a block's MIDI for a note at its first sample to play them.
    void setNoteParams(const Params& params) noexcept HBA_NONBLOCKING;

    // One producer publishes the player's sample off the audio thread. Only the newest pending
    // source is needed, even when the host has suspended playback. process() borrows it without a copy.
    void setUserSample(std::shared_ptr<const SampleData> data, std::uint32_t generation) noexcept;

    void noteOn(int midiNote, float velocity, int memberChannel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int memberChannel = 1, float releaseVelocity = 0.0f) noexcept HBA_NONBLOCKING;
    void allNotesOff(int member = 0) noexcept HBA_NONBLOCKING;
    // The sustain pedal, applied at once so a note-off at the pedal's own timestamp sees it.
    void setSustain(bool down, int member = 0) noexcept HBA_NONBLOCKING;

    // Per MPE member channel: bend in semitones, pressure 0..1, slide -1..1; and polyphonic aftertouch per note.
    void setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING;
    void setChannelSlide(int channel, float normMinus1To1) noexcept HBA_NONBLOCKING;
    void setNotePressure(int midiNote, float norm01, int member = 0) noexcept HBA_NONBLOCKING;
    void clearNotePressures(int member = 0) noexcept HBA_NONBLOCKING;
    void clearMemberExpression() noexcept HBA_NONBLOCKING;

    // A note (or chord) played by clicking the stage.
    void setTouchPlayState(bool active, int midiNote, int chordMode = 0) noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept HBA_NONBLOCKING;

    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // The engine's own filter stages, run offline for the truth tests that hold the editor's pictures to the sound.
    static double measureZPlaneBlock(const zplane::Setting& setting, double sampleRate, const double* in, double* out,
                                     int numSamples);
    static double measureReconBlock(Recon recon, double clockHz, double sampleRate, const double* in, double* out,
                                    int numSamples);
    static double measurePreampBlock(double amount, const double* in, double* out, int numSamples);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vn
