// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The ear: what a track's sound is doing, measured about every 11 ms on the audio thread (st/heard.h). One window of
// 2048 samples at 48 kHz (43 ms, longer in samples at higher rates) gives the spectrum, its balance, brightness and
// flatness and the attacks; a second, twice as long and at a quarter of the rate, gives the pitch, so a 41 Hz sub is
// heard over more than three of its cycles.
//
// Loudness and spectral flatness are the two measures Mitcheltree, Tan and Reiss read hidden modulation by on real
// synthesizers (Modulation Discovery with Differentiable Digital Signal Processing, WASPAA 2025). They need a sound on
// its own, which a plug-in on one track has.
//
// Pure C++20: no threads, no I/O; listen() is [[clang::nonblocking]].
#pragma once

#include "st/heard.h"

#include <hba/dsp/nonblocking.h>

#include <memory>

namespace st {

class Ear {
  public:
    struct Settings {
        float gain = 1.0f; // linear, before anything is measured
        float lowSplitHz = 160.0f;
        float highSplitHz = 2800.0f;
        // The times to go 90% of the way.
        float riseSec = 0.010f;
        float fallSec = 0.140f;
        float onsetFallSec = 0.260f;
        float threshold = 0.25f; // 0..1
    };

    Ear();
    ~Ear();
    Ear(const Ear&) = delete;
    Ear& operator=(const Ear&) = delete;

    // Allocates nothing after construction, but fills tables: call it outside the audio thread.
    void prepare(double sampleRate);
    void reset() noexcept HBA_NONBLOCKING;

    // Hears a block. A sample that is not a number counts as silence.
    void listen(const Settings& settings, const float* left, const float* right,
                int numSamples) noexcept HBA_NONBLOCKING;

    // The newest frame; its `frame` changes when there is a new one.
    const Heard& heard() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace st
