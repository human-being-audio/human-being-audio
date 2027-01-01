// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hitglide's DSP engine: closed-loop Gauss-Legendre boundary-value ballistic trigger & pitch-fusion
// engine, band-selective rolling stereo transient capture ring with Last-4 hit history & Freeze
// snapshot, lock-free dropped UserSample exchange, 6-timbre internal transient kit, 16-voice
// sub-sample Hermite PSOLA grain pool, single-clock phase-locked harmonic & chord carrier with
// 8-band Matched spectral imprint, ballistic dynamics contour, Beat-1 release modes, LR4 mono sub
// anchor, 23-model shared studio filter, ADAA2 saturation, dispersion character, stereo diffusion
// space, dry ducking, 32-route modulation matrix (with live Fusion source), and 4 Motion
// modulators. Zero-allocation on the audio path, [[clang::nonblocking]] verified, 0-sample latency.
#pragma once

#include "rc/modulation.h"
#include "rc/modulators.h"
#include "rc/params.h"
#include "rc/sample.h"
#include "rc/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <cstdint>
#include <memory>

namespace rc {

struct Transport {
    double bpm = 140.0;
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

    // Allocates rolling capture rings, kit buffers, filter combs, and space lines. Call off audio thread.
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what the effect holds of its input and keeps the notes and controllers: a host's bypass ends
    // with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    // Lock-free user sample & capture history bridge (message thread -> audio thread / snapshot read).
    void setUserSample(const UserSample& sample);
    void clearUserSample();
    void restoreFrozenLiveSample(const UserSample& sample); // an empty one lets go of the hit held
    bool copyActiveLiveSample(UserSample& out) const;
    // Changes whenever copyActiveLiveSample's hit does.
    std::uint32_t liveHitVersion() const noexcept;
    void selectHitSlot(int slot) noexcept; // -1 = auto newest, 0..3 = lock history slot
    void auditionHit() noexcept;

    // MIDI expression (audio thread): Key, Bend, Wheel, Slide (CC74), Pressure.
    void noteOn(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    // Processes stereo audio in place with optional stereo sidechain for follower/ducking.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;
    // How long it sounds once the input and the notes end, a phrase they launched included.
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    // How long it rings once a phrase has landed.
    double releaseSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rc
