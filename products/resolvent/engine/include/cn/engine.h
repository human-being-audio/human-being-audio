// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Resolvent's engine. Every partial in the input moves, as one piece with its own phase, toward the target's
// tones: the notes you choose (or play), a harmonic series, or the partials of the sidechain. What is not a
// partial (breath, noise, the hits of drums) stays where it was, so the mix keeps its air and its punch. The
// echo's repeats go round the same mover, so each one moves further into the harmony or climbs. Below the low
// guard nothing moves. Pure C++20, zero-allocation on the audio path, [[clang::nonblocking]] verified.
#pragma once

#include "cn/dsp_law.h"
#include "cn/modulation.h"
#include "cn/modulators.h"
#include "cn/params.h"
#include "cn/telemetry.h"

#include <hba/dsp/member_notes.h>
#include <hba/dsp/nonblocking.h>

#include <memory>
#include <vector>

namespace cn {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
};

class Engine {
  public:
    static constexpr int kControlInterval = 32;
    // The longest echo, at any tempo.
    static constexpr double kMaxEchoSeconds = law::kMaxEchoSeconds;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Sizes the STFT for the sample rate and allocates everything the audio path uses. Off the audio thread.
    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what is buffered (the analysis, the echo, the delayed dry, the limiter) and keeps the notes held: a
    // host's bypass ends with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;

    // Held notes set the target (with MIDI Notes on) and drive Key. A note let go while others stay down leaves it;
    // a chord let go together stays.
    void setFingers(const hba::dsp::ExpressiveChord& chord) noexcept HBA_NONBLOCKING;
    void noteOn(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel = 1) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;
    // The player set the target by hand, maybe to the settings it already has: the chord MIDI Notes kept is let go
    // (a change to the target's own settings lets go of it too). Keys still down keep theirs.
    void letGoOfHeld() noexcept HBA_NONBLOCKING;

    // Processes stereo audio in place; the sidechain, when there is one, is a Sidechain target's tones.
    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    int fftSize() const noexcept HBA_NONBLOCKING;
    double sampleRate() const noexcept HBA_NONBLOCKING;
    // How long the output sounds once the input is silent, down to -90 dBFS, as far as the routes can move the
    // echo. Infinite while Hold or an Audition loop plays on its own.
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // The audition loop alone, from the start of its two bars.
    static void renderAuditionStem(AuditionLoop loop, double sampleRate, double bpm, int numSamples,
                                   std::vector<float>& outLeft, std::vector<float>& outRight);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// One note held across a render, by sample.
struct RenderNote {
    int note = 60;
    int start = 0;
    int length = 0;
};

// Renders `input` (and the sidechain) through a fresh engine, latency removed: the output is as long as the input
// plus `tailSamples`. The plug-in's bounce, the renderer and the tests all render this way.
void renderOffline(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate,
                   double bpm, const std::vector<float>& inLeft, const std::vector<float>& inRight,
                   const std::vector<float>* scLeft, const std::vector<float>* scRight,
                   const std::vector<RenderNote>& notes, int tailSamples, std::vector<float>& outLeft,
                   std::vector<float>& outRight);

// What a preset's library print is measured over: one bar at 128 BPM of the studio's bass-and-drums test material
// (hba/core/test_signals.h) through the preset, at 48 kHz.
inline constexpr double kPrintRate = 48000.0;
void renderPrint(const Params& params, const ModRoutes& routes, const ModCurves& curves, std::vector<float>& outLeft,
                 std::vector<float>& outRight);

} // namespace cn
