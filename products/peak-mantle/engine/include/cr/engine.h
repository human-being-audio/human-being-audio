// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Peak Mantle's DSP engine:
//   Stage 1: Ultra-Short Dispersive Allpass Chirp pre-conditioner (0.000 dB flat magnitude)
//   Stage 2: Phase-Coherent 3-Band Upward-Downward OTT (Dynamic LR4 or linear-phase splits)
//   Stage 3: 24-Band Bark Perceptual Masking Clipper with 8x HIIR ADAA2 ceiling
//   Stage 4: 4x Inter-Sample Peak Lookahead Safety Limiter, Auto-Gain, Delta & BS.1770-4 Loudness
// Pure C++20, zero-allocation on the audio path, [[clang::nonblocking]] verified.
#pragma once

#include "cr/crest.h"
#include "cr/modulation.h"
#include "cr/modulators.h"
#include "cr/params.h"
#include "cr/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <memory>

namespace cr {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
};

class Engine {
  public:
    static constexpr int kControlInterval = 8;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Prepares internal state for sampleRate and maxBlockSize. Call outside the audio thread.
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what the effect holds of its input and keeps the notes and controllers: a host's bypass ends
    // with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    // MIDI expression (audio thread): Key, Bend, Wheel, Slide (CC74), Pressure.
    void noteOn(int midiNote) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    // Processes stereo audio in place with optional stereo sidechain for follower/modulation.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    // Sample-aligned host bypass helper: delays stereo audio by exact latencySamples().
    void advanceDryDelay(float* left, float* right, int numSamples) noexcept HBA_NONBLOCKING;

    static int latencySamplesFor(const Params& params, double sampleRate) noexcept HBA_NONBLOCKING {
        return params.choice(ParamId::latencyMode) == static_cast<int>(LatencyMode::precision)
                   ? law::precisionLatencySamples(sampleRate)
                   : 0;
    }

    int latencySamples() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cr
