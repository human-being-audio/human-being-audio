// SPDX-License-Identifier: AGPL-3.0-or-later
// Datum DSP engine: Nord-philosophy pure kick synthesis (Sine, Twin-T, Schroeder
// Harmonic, Berger Membrane + Helmholtz Cavity), phase-native 3-band sculpting,
// Orchard PhaseRotator, Sub-Link live sidechain bass alignment, and A/B/C/D composer.
// Engine::process is strictly [[clang::nonblocking]] and zero-allocation.
#pragma once

#include "dt/nonblocking.h"
#include "dt/params.h"
#include "dt/pattern.h"

#include <hba/dsp/envelope_curve.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace dt {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
};

struct ClickSample {
    static constexpr int kMaxSamples = 48000;
    // A voice plays its impact layer (beater, FM, noise and this sample) for its first kWindowSeconds.
    static constexpr double kWindowSeconds = 0.140;
    // Auto-align may delay the sample (negative offsetSamples) by up to this much to land its peak on
    // the core's first peak, so only kWindowSeconds - kMaxDelaySeconds of it can ever play in full.
    static constexpr double kMaxDelaySeconds = 0.008;
    static constexpr double kPlayableSeconds = kWindowSeconds - kMaxDelaySeconds;
    static constexpr double kFadeOutSeconds = 0.004;
    // Rates a click may carry. Files and sessions are untrusted, and every size derived from the rate
    // (playable length, auto-align window) must stay small.
    static constexpr double kMinSampleRate = 8000.0;
    static constexpr double kMaxSampleRate = 768000.0;
    static bool supportedRate(double rate) noexcept {
        return std::isfinite(rate) && rate >= kMinSampleRate && rate <= kMaxSampleRate;
    }

    std::vector<float> mono;
    double sampleRate = 48000.0;
    // Source sample read at the voice's first output sample. Positive skips into the sample;
    // negative (down to -kMaxDelaySeconds) delays it.
    int offsetSamples = 0;
    float polarity = 1.0f; // +1 or -1
    std::string name;

    bool valid() const noexcept { return !mono.empty(); }

    // Cuts the sample to kPlayableSeconds (and kMaxSamples) and fades its last kFadeOutSeconds out, so
    // whatever offset auto-align picks, the voice's impact window never cuts it off mid-waveform.
    // (Import does this; a recalled session only needs it if it holds more than playableSamples().)
    void trimToPlayable();
    std::size_t playableSamples() const noexcept;
    int maxDelaySamples() const noexcept;
    // sampleRate if supported, else 48 kHz.
    double effectiveRate() const noexcept { return supportedRate(sampleRate) ? sampleRate : 48000.0; }
};

struct PreviewSnapshot {
    std::array<float, kScopePoints> subWave{};
    std::array<float, kScopePoints> bodyWave{};
    std::array<float, kScopePoints> clickWave{};
    std::array<float, kScopePoints> sumWave{};
    std::array<float, kScopePoints> pitchNorm{};
    float effectiveLengthMs = 145.0f;
    float truePeakDb = -60.0f;
    float rmsDb = -60.0f;
    float crestDb = 0.0f;
    float dcPercent = 0.0f;
    float zeroCrossNorm = 1.0f;
};

struct TelemetrySnapshot {
    float peakL = 0.0f;
    float peakR = 0.0f;
    float truePeakDb = -60.0f;
    float rmsDb = -60.0f;
    float crestDb = 0.0f;
    float dcPercent = 0.0f;
    float limiterGrDb = 0.0f;

    // Live Sub-Link sidechain bass alignment telemetry
    bool scActive = false;
    float scCorrelation = 0.0f;
    float scPeakDeltaDb = 0.0f;
    float scRootHz = 0.0f;

    int activeVoices = 0;
    int lastSlot = 0;
    int lastMidiNote = 36;
    int currentSeqStep = -1;
    bool sounding = false;

    std::array<float, kScopePoints> kickScope{};
    std::array<float, kScopePoints> scScope{};
    std::array<float, kScopePoints> sumScope{};
};

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 4);
    void reset() noexcept DT_NONBLOCKING;

    void triggerMidi(int midiNote, float velocity = 0.95f) noexcept DT_NONBLOCKING;
    void triggerSlot(int slotIndex, float velocity = 0.95f) noexcept DT_NONBLOCKING;
    void noteOff(int midiNote) noexcept DT_NONBLOCKING;
    void allNotesOff() noexcept DT_NONBLOCKING;

    void setCurves(const hba::dsp::EnvelopeCurve& pitchCurve,
                   const hba::dsp::EnvelopeCurve& ampCurve) noexcept DT_NONBLOCKING;
    void setPattern(const ComposePattern& pattern) noexcept DT_NONBLOCKING;

    // Called from message/worker thread to publish or clear an optional drop-in click WAV.
    void publishClickSample(const ClickSample& sample);
    void clearClickSample() noexcept DT_NONBLOCKING;

    // Real-time audio path: zero allocations, lock-free, syscall-free.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* sidechainL = nullptr, const float* sidechainR = nullptr) noexcept DT_NONBLOCKING;

    // Whole-sample delay of every output path (the body shaper's oversampler; sub and impact are matched to it).
    int latencySamples() const noexcept DT_NONBLOCKING;
    int oversamplingFactor() const noexcept DT_NONBLOCKING;
    const TelemetrySnapshot& telemetry() const noexcept DT_NONBLOCKING;

    // Deterministic single-shot preview renderer for instant 60 FPS UI metrology.
    // The single-hit preview excludes the running sequencer, reference bass and velocity humanisation.
    static Params previewParameters(Params p) {
        p[ParamId::seqRun] = 0.0f;
        p[ParamId::refBassMode] = 0.0f;
        p[ParamId::humanize] = 0.0f;
        return p;
    }

    static PreviewSnapshot renderPreview(const Params& params, const hba::dsp::EnvelopeCurve& pitchCurve,
                                         const hba::dsp::EnvelopeCurve& ampCurve, const ComposePattern& pattern,
                                         const ClickSample* click = nullptr, int slotIndex = 0,
                                         double sampleRate = 48000.0);

    // Sub-Link solvers: find optimal startPhase (0..360 deg) aligning kick to captured sidechain wave.
    // slotIndex is the kit slot the scope was captured from (TelemetrySnapshot::lastSlot).
    static float solveSubLinkPhase(const Params& params, const hba::dsp::EnvelopeCurve& pitchCurve,
                                   const hba::dsp::EnvelopeCurve& ampCurve, const ComposePattern& pattern,
                                   const std::array<float, kScopePoints>& sidechainScope, int slotIndex = 0,
                                   float* outBestCorr = nullptr);

    // Auto-aligns an external click sample to the core: the sample's main peak (largest |x| in its first
    // 20 ms) is placed on the core's first peak (first extremum reaching half the core's largest |y| in
    // its first 8 ms, active slot, no click layer), and its polarity is flipped if the two peaks disagree.
    static void autoAlignClick(const Params& params, const hba::dsp::EnvelopeCurve& pitchCurve,
                               const hba::dsp::EnvelopeCurve& ampCurve, const ComposePattern& pattern,
                               ClickSample& sample);

    // Offline high-precision WAV renderer (one-shot at sample 0 OR full context pattern loop). The
    // oversampler latency is removed, so a one-shot starts at sample 0. `cancelled` is polled every block;
    // once it returns true the render stops and both outputs come back empty.
    static void renderOffline(const Params& params, const hba::dsp::EnvelopeCurve& pitchCurve,
                              const hba::dsp::EnvelopeCurve& ampCurve, const ComposePattern& pattern,
                              const ClickSample* click, double sampleRate, double bpm, bool renderPatternLoop,
                              int slotIndex, std::vector<float>& outLeft, std::vector<float>& outRight,
                              const std::function<bool()>& cancelled = {});

    // Export current ComposePattern as 960-PPQ Type-0 Standard MIDI File bytes.
    static std::vector<std::uint8_t> encodePatternMidi(const Params& params, const ComposePattern& pattern, double bpm);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dt
