// SPDX-License-Identifier: AGPL-3.0-or-later
// Datum DSP engine: pure kick synthesis (Sine, Twin-T, Schroeder Harmonic, Berger Membrane + Helmholtz
// Cavity), phase-native 3-band sculpting, the PhaseRotator, Sub-Link live sidechain bass alignment, the
// A/B/C/D composer, and the modulation matrix (dt/modulation.h) with its envelopes and LFO.
// Engine::process is strictly [[clang::nonblocking]] and zero-allocation.
#pragma once

#include "dt/modulation.h"
#include "dt/modulators.h"
#include "dt/nonblocking.h"
#include "dt/params.h"
#include "dt/patch.h"
#include "dt/pattern.h"
#include "dt/telemetry.h"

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
    // A voice plays this sample for its first kWindowSeconds (the beater, FM and noise end on their own decays).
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
    void trimToPlayable();
    std::size_t playableSamples() const noexcept;
    int maxDelaySamples() const noexcept;
    // sampleRate if supported, else 48 kHz.
    double effectiveRate() const noexcept { return supportedRate(sampleRate) ? sampleRate : 48000.0; }
};

// The click as a voice plays it at `rate`: element n is the sample n output samples into the hit, its offset
// (a skip or a delay) applied and its polarity not. Band-limited: a Kaiser-windowed sinc whose passband ends at
// 0.9 x the lower Nyquist and whose stopband (100 dB down) starts at it, so nothing above the output's Nyquist
// folds back. At most ClickSample::kMaxSamples long (a click cut there is faded out); empty for an invalid click.
// Off the audio thread: it allocates.
std::vector<float> resampleClick(const ClickSample& sample, double rate);

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // `oversamplingFactor` is the body shaper's (4, 8 or 16; kQualityFactors), run at every host rate.
    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 4);
    void reset() noexcept DT_NONBLOCKING;

    void triggerMidi(int midiNote, float velocity = kFullVelocity) noexcept DT_NONBLOCKING;
    void triggerSlot(int slotIndex, float velocity = kFullVelocity) noexcept DT_NONBLOCKING;
    void noteOff(int midiNote) noexcept DT_NONBLOCKING;
    void allNotesOff() noexcept DT_NONBLOCKING;

    // Each setter only does work when its value changed, so the audio thread may call them every block.
    void setPatch(const Patch& patch) noexcept DT_NONBLOCKING;
    void setCurves(const hba::dsp::EnvelopeCurve& pitchCurve,
                   const hba::dsp::EnvelopeCurve& ampCurve) noexcept DT_NONBLOCKING;
    void setPattern(const ComposePattern& pattern) noexcept DT_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept DT_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept DT_NONBLOCKING;

    // Called from message/worker thread to publish or clear an optional drop-in click WAV. The engine keeps the
    // sample and plays it resampled (resampleClick) to its rate, again whenever prepare() changes the rate.
    void publishClickSample(const ClickSample& sample);
    void clearClickSample();

    // Real-time audio path: zero allocations, lock-free, syscall-free.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* sidechainL = nullptr, const float* sidechainR = nullptr) noexcept DT_NONBLOCKING;

    // Whole-sample delay of every output path (the body shaper's oversampler; sub and impact are matched to it),
    // as reported to the host. The oversampler's exact delay is latencyExact().
    int latencySamples() const noexcept DT_NONBLOCKING;
    double latencyExact() const noexcept DT_NONBLOCKING;
    int oversamplingFactor() const noexcept DT_NONBLOCKING;
    const TelemetrySnapshot& telemetry() const noexcept DT_NONBLOCKING;

    // The single-hit preview leaves out the running sequencer, the reference bass and Humanize.
    static Params previewParameters(Params p) {
        p[ParamId::seqRun] = 0.0f;
        p[ParamId::refBassMode] = 0.0f;
        p[ParamId::humanize] = 0.0f;
        return p;
    }

    // One hit (kit slot `slotIndex`, kFullVelocity) through the live chain at `sampleRate` and the Quality the
    // parameters set, with its routes, for the stage's picture: 256-point peak-signed waves of the sub, the body
    // after the shaper, the impact layer and the sum.
    static PreviewSnapshot renderPreview(const Params& params, const Patch& patch, const ClickSample* click = nullptr,
                                         int slotIndex = 0, double sampleRate = 48000.0);

    // Sub-Link: the Start phase (0..360 deg) that lines the kick up with the bass captured on the sidechain. `hit`
    // is the hit the scope was captured after (TelemetrySnapshot::scopeHit): the solver strikes the same slot on the
    // same note at the same velocity, so a soft hit or a Chromatic note is matched as it was played.
    static float solveSubLinkPhase(const Params& params, const Patch& patch,
                                   const std::array<float, kScopePoints>& sidechainScope, const HitReport& hit,
                                   float* outBestCorr = nullptr);

    // Auto-aligns an external click sample to the core: the sample's main peak (largest |x| in its first
    // 20 ms) is placed on the core's first peak (first extremum reaching half the core's largest |y| in
    // its first 8 ms, active slot, no click layer), and its polarity is flipped if the two peaks disagree.
    static void autoAlignClick(const Params& params, const Patch& patch, ClickSample& sample);

    // Offline WAV renderer (one hit at sample 0, or the pattern loop) at kBounceOversampling. The oversampler's
    // latency is removed, so a one-shot starts at sample 0. `cancelled` is polled every block; once it returns
    // true the render stops and both outputs come back empty. A one-shot runs `fixedSeconds` when that is
    // positive, else its hit's length plus 45 ms.
    static void renderOffline(const Params& params, const Patch& patch, const ClickSample* click, double sampleRate,
                              double bpm, bool renderPatternLoop, int slotIndex, std::vector<float>& outLeft,
                              std::vector<float>& outRight, const std::function<bool()>& cancelled = {},
                              double fixedSeconds = 0.0, float velocity = kFullVelocity);

    // Export current ComposePattern as 960-PPQ Type-0 Standard MIDI File bytes.
    static std::vector<std::uint8_t> encodePatternMidi(const Params& params, const ComposePattern& pattern, double bpm);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dt
