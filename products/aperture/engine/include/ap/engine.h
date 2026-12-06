// SPDX-License-Identifier: AGPL-3.0-or-later
// Aperture's DSP engine: playable non-exponential Dark Velvet Noise (DVN) early/mid chamber
// paired with an 8x8 Kronecker-scattered nonlinear shimmer and Doppler-wall FDN, LR4 Mono Sub
// Shield, unity-sum Transient Shield, envelope-follower Ducking, 1 kHz bilinear Tilt, look-ahead
// safety Limiter, and 32-route modulation matrix with four Motion modulators.
// Pure C++20, zero-allocation on the audio path, [[clang::nonblocking]] verified.
#pragma once

#include "ap/modulation.h"
#include "ap/modulators.h"
#include "ap/nonblocking.h"
#include "ap/params.h"
#include "ap/space.h"
#include "ap/telemetry.h"

#include <memory>

namespace ap {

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

    // Allocates all delay rings and limiter buffers. Call outside the audio thread.
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept AP_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept AP_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept AP_NONBLOCKING;

    // MIDI expression (audio thread): Key, Bend, Wheel, Slide (CC74), Pressure.
    void noteOn(int midiNote) noexcept AP_NONBLOCKING;
    void noteOff(int midiNote) noexcept AP_NONBLOCKING;
    void pitchBend(float semitones) noexcept AP_NONBLOCKING;
    void setModWheel(float norm01) noexcept AP_NONBLOCKING;
    void setTimbre(float norm01) noexcept AP_NONBLOCKING;
    void setAftertouch(float norm01) noexcept AP_NONBLOCKING;
    void allNotesOff() noexcept AP_NONBLOCKING;

    // Processes stereo audio in place with optional stereo sidechain for follower/ducking.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept AP_NONBLOCKING;

    int latencySamples() const noexcept AP_NONBLOCKING;
    double sampleRate() const noexcept AP_NONBLOCKING;
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    const TelemetrySnapshot& telemetry() const noexcept AP_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ap
