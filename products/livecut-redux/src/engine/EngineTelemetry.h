// SPDX-License-Identifier: GPL-3.0-or-later
// Builds the editor's snapshot (lc::Telemetry) from the Cutter and the modulation runtime, JUCE-free, on the audio
// thread: the phrase as planned and played, the playhead, the levels over the phrase, the meters and the
// modulation as played. The processor adds what only it knows (the transport, the gate, the latency, the meters).
#pragma once

#include "engine/Cutter.h"
#include "engine/ModulationRuntime.h"
#include "hba/dsp/nonblocking.h"

#include <lc/telemetry.h>

#include <array>
#include <cstdint>

namespace livecut::engine {

// The input's and the output's peak level over the current phrase, kWaveBinsPerBar bins a bar. A new phrase
// starts it afresh.
class PhraseWaves {
  public:
    // One rendered sample, from Observer::processOutput (where the Cutter reads the sample being rendered): its
    // input (dry) and output at its place in the current phrase, before swing.
    void add(const Cutter&, float inLeft, float inRight, float outLeft, float outRight) noexcept HBA_NONBLOCKING;
    void clear() noexcept HBA_NONBLOCKING;
    void copyTo(lc::Telemetry&) const noexcept HBA_NONBLOCKING;
    // The bin `units` into a phrase falls in, or -1 outside it.
    static int binOf(double units, int unitsPerBar) noexcept HBA_NONBLOCKING;

  private:
    std::array<float, lc::kWaveBins> input{};
    std::array<float, lc::kWaveBins> output{};
    std::uint32_t phrase = 0;
};

// Only the cut still playing at the end of the host buffer is visible. Use the
// final output samples so delayed, mixed, limited and auditioned audio all agree.
class SlicePeaks {
  public:
    void add(lc::SliceCursor end, const float* left, const float* right, int frames) noexcept HBA_NONBLOCKING;
    void clear() noexcept HBA_NONBLOCKING;
    void copyTo(lc::SliceWave&) const noexcept HBA_NONBLOCKING;

  private:
    struct Peak {
        int age = 0;
        float level = 0;
    };
    lc::SliceCursor cursor{};
    std::array<Peak, lc::SliceWave::bins> peaks{};
};

// What only the processor knows.
struct HostFacts {
    bool playing = false;
    bool engaged = true;      // Play: Held: Cut held or latched (always true for Always)
    bool released = false;    // Play: Held and nothing holds Cut
    bool streamError = false; // a source unavailable, the spectral engine fell behind
    float gateGain = 1.0f;
    double hostPpq = 0.0; // at the last sample heard, latency accounted
    double bpm = 120.0;
    double beatsPerBar = 4.0;
    double sampleRate = 48000.0;
    int latency = 0;
    float inPeakL = 0.0f, inPeakR = 0.0f, outPeakL = 0.0f, outPeakR = 0.0f, limiterGr = 0.0f;
};

// Fills `telemetry` from the Cutter, the runtime and the host's facts (the waves are copied by PhraseWaves). The
// phrase report's startPpq comes from the runtime, which placed it on the host's timeline.
void fillTelemetry(lc::Telemetry&, const Cutter&, const ModulationRuntime&, const HostFacts&) noexcept HBA_NONBLOCKING;

// A modulator's clock as its lane time reads it: the host's quarter notes (Sync), the phrase's (Retrig, Envelope),
// the free seconds (Free) or the phrase's (Free R).
double modClockOf(const lc::ModConfigs&, int mod, const lc::PhraseClock&) noexcept HBA_NONBLOCKING;

} // namespace livecut::engine
