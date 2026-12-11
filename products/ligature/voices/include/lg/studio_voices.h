// SPDX-License-Identifier: AGPL-3.0-or-later
// Studio voices: Ligature's parts played through the studio's own instruments instead of the built-in keys synth.
//   chords  Torus Glide, "Super Organ Risset Cathedral" (dry, warm Copedent organ/keys)
//   bass    Lineage, "Speaker-Safe Warm Sub" (focused mono sub/analog bass)
//   melody  Torus Glide, "Glass Bell Shepard Halo" (dry centered bell-lead in tight unison)
//   arp     Strike Body, "Glass Bell Perc" (retuned into a pure harmonic chromatic kalimba/marimba pluck)
//   kick    Datum, "Damped Felt" (soft damped downbeat tap)
//   clap    Strike Body, "Liquid Rim Snare" (dry rim-click downbeat accent)
//   hat     a dry quarter-note studio woodblock tick
// Each voice is EQ-separated and trimmed to sit at the keys synth's level for its part. Allocation happens only in
// prepare(); every other call is [[clang::nonblocking]].
#pragma once

#include "lg/voice_renderer.h"

#include <memory>

namespace lg {

class StudioVoices final : public VoiceRenderer {
  public:
    StudioVoices();
    ~StudioVoices() override;
    StudioVoices(const StudioVoices&) = delete;
    StudioVoices& operator=(const StudioVoices&) = delete;

    // Message thread, before playback: builds every instrument from its embedded factory preset.
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING override;

    // Samples the studio voices sound behind the notes that trigger them: the instruments' look-ahead limiters,
    // aligned to the slowest so the parts stay together. Deliberately not reported to the host as plugin latency:
    // Ligature's main output is MIDI for other instruments, and host delay compensation would shift that MIDI too.
    int latencySamples() const noexcept HBA_NONBLOCKING;
    // Seconds the voices sound on after their last note-off or hit, behind latencySamples(). Zero until prepare().
    double tailSeconds() const noexcept;
    // False until prepare() has loaded every embedded preset; the voices stay silent until then.
    bool presetsLoaded() const noexcept HBA_NONBLOCKING;

    void noteOn(int role, int pitch, float velocity) noexcept HBA_NONBLOCKING override;
    void noteOff(int role, int pitch) noexcept HBA_NONBLOCKING override;
    void drum(int kind, float velocity) noexcept HBA_NONBLOCKING override;
    void releaseAll() noexcept HBA_NONBLOCKING override;
    void render(float* left, float* right, int count, float gain, double bpm, double beat,
                bool playing) noexcept HBA_NONBLOCKING override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lg
