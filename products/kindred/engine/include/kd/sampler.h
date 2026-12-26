// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "engine.h"
#include "envelope.h"
#include <kd/kit.h>
#include <kd/modulation.h>
#include <kd/params.h>
#include <kd/telemetry.h>
#include <hba/dsp/hit_grid.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>
namespace kd {
// Nonzero content hashes allow the worker to reuse unchanged rendered sounds.
using SoundKeys = std::array<std::array<std::uint8_t, 32>, kPads>;
// Solo wins: while any pad is soloed, exactly the soloed pads sound, muted or not.
bool audible(const Params&, std::size_t pad) noexcept HBA_NONBLOCKING;

// A non-interleaved stereo output buffer pair for an aux bus (null pointers indicate a disabled bus).
struct StereoOut {
    float* left = nullptr;
    float* right = nullptr;
};
using AuxOutputs = std::array<StereoOut, kPads>;

// One pad's values as the voice plays them this control tick. Classic takes Start at the hit; every other engine moves
// its head with it.
struct PadPlay {
    double gain = 1, pan = 0, tune = 0, speed = 1;
    Reading reading{};
    double start = 0, loop = 0, end = 1;
    double fade = 0, sustain = 1; // fade in frames
    AhdsrTimes times{};
    PadMode mode = PadMode::oneShot;
    PadEngine engine = PadEngine::classic;
    bool reverse = false;
    int choke = 0, bus = 0, output = 0;
    // The sample engines' rows, in hba::core::SampleField's order.
    std::array<float, hba::core::kSampleFieldCount> rows{};
    // Whether Granular keeps to a voice's budget, thinning its quietest taps where their grains would cost more: off
    // where nothing waits for the audio (Sampler::setDeadline).
    bool budget = true;
    static PadPlay of(const Params& played, std::size_t pad, double rate) noexcept HBA_NONBLOCKING;
};

// The routes, the Motion modulators' curves and the mod wheel's position a kit plays with. The wheel is what the Wheel
// routes read; where it plays Macro 1 instead, the parameters hold that.
struct Modulation {
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    float wheel = 0;
    bool operator==(const Modulation&) const = default;
};

// The host's transport as a block starts: its tempo (0 when it reports none), its position in quarter notes, whether
// it runs, and whether it reports a position at all (a host without one leaves the beat on its own clock).
struct HostClock {
    double bpm = 0;
    double ppq = 0;
    bool playing = false;
    bool present = false;
};

namespace detail {
struct PreparedClip;
}
struct PadAudio {
    std::shared_ptr<const detail::PreparedClip> source;
    std::size_t frames{};
    double rate{};
    float matchRatio = 1.f;
};
using KitAudio = std::array<PadAudio, kPads>;

// How long a pad's region plays once through, Start to End, in frames at the prepared rate. A head that does not move
// plays it as long as the file does.
std::size_t regionFrames(const PadAudio&, const Params&, std::size_t pad) noexcept HBA_NONBLOCKING;
// The pad's decoded file as `bins` pairs of its lowest and highest sample of either side, across its whole length;
// empty for an empty pad.
std::vector<float> padPeaks(const PadAudio&, std::size_t bins);
// One full-velocity hit of a pad as the kit plays it with no deadline (Sampler::setDeadline), through the same sampler
// and its routes, with its level, pan and bus level but not the output level, muted or not: interleaved stereo at the
// prepared rate. It is the pad's first hit since the matrix's Random restarted. Gate and Loop pads release after
// regionFrames. `cancelled` is asked once a block and once a model frame: true stops the render, which returns nothing.
std::vector<float> renderPad(const PadAudio&, const Params&, std::size_t pad, const Modulation& = {},
                             const std::function<bool()>& cancelled = {});
// Where a step of the beat's chain starts, in quarter notes from the pass's start: what a MIDI file of the beat plays
// the same notes by.
struct BeatStep {
    std::size_t variation = 0, step = 0;
    double beats = 0;
};
// One chain pass of the beat as an offline sampler with no deadline plays the bank `audio` was rendered into, after one
// pass that lets every tail reach the loop's start: interleaved stereo at `rate`, through the routes, without the
// output level, every pad on Main. A pad muted or left out by a solo is silent, as it is live. It plays on the host's
// grid where Follow host is on and on the beat's own clock where it is off, which a swing that moves tells apart.
// `cancelled` as renderPad's; `steps`, where it is given, gets each step of the pass as it played.
std::vector<float> renderBeat(const KitAudio& audio, const SoundKeys& keys, const Params& params, const Beat& beat,
                              double bpm, double rate, const Modulation& = {},
                              const std::function<bool()>& cancelled = {}, std::vector<BeatStep>* steps = nullptr);
// Whether a Motion lane or a hit moves Swing, so only the beat played tells where its steps start.
bool swingIsPlayed(const Modulation&) noexcept;
// Each step of that pass, through its chain. A swing only the macros and the wheel move is worked out. One that is
// played is read from the beat, which takes as long as its print: for a worker, never the message thread.
std::vector<BeatStep> beatSteps(const KitAudio& audio, const SoundKeys& keys, const Params& params, const Beat& beat,
                                double bpm, double rate, const Modulation& = {});
// Additive's model of a pad's clip (hba/dsp/partial_model.h), made by one worker, never the audio thread, unless it is
// made: the pad's Additive plays it from then on, and a hit struck before then plays Classic to its end. `cancelled`
// is asked once a model frame; false when it stopped the analysis.
bool analysePartials(const PadAudio&, const std::function<bool()>& cancelled = {});
// Additive's model of a pad's sound as the editor draws it: each slot's partial, strongest first, at `columns` times
// evenly across the file, its frequency in Hz (0 where it is silent) and its level re the loudest partial, through
// the law with the pad's `rows` but every slot and no Shift, which the picture applies itself. `progress` is how far
// the analysis is, 1 once the model is made; the tracks are empty until then.
struct PartialTracks {
    std::vector<std::vector<float>> hz, level;
    float progress = 0;
};
PartialTracks partialTracks(const PadAudio&, const std::array<float, hba::core::kSampleFieldCount>& rows, int columns);
// How far the pad's Additive model is made, 0..1: 1 once it is, 0 for an empty pad. Cheap enough to read every frame.
float partialProgress(const PadAudio&) noexcept;
// What the Engine tab draws under Spectral: the pad's clip measured as frequency over time (hba::dsp::hit::measure, its
// two sides, its whole length) in dB re its loudest cell, made by one worker, never the audio thread, unless it is
// made. `cancelled` is asked before it starts; false when it did not.
bool measureSpectrum(const PadAudio&, const std::function<bool()>& cancelled = {});
// The pad's measured spectrum, keeping its clip alive; null until it is made.
std::shared_ptr<const hba::dsp::hit::Cells> padSpectrum(const PadAudio&);
// What the pads ask a worker to make, a bit a pad: Additive's model of a pad set to Additive, Spectral's measured
// spectrum of one set to Spectral.
struct AnalysisAsks {
    std::uint32_t partials = 0, spectra = 0;
    explicit operator bool() const noexcept { return (partials | spectra) != 0; }
    AnalysisAsks& operator|=(const AnalysisAsks& o) noexcept {
        partials |= o.partials;
        spectra |= o.spectra;
        return *this;
    }
};
// The output level as gain: its lowest step is silence.
inline double outputGain(const Params& p) noexcept HBA_NONBLOCKING {
    const auto db = static_cast<double>(p[ParamId::level]);
    return db <= static_cast<double>(spec(ParamId::level).min) ? 0.0 : std::pow(10.0, db / 20.0);
}
// The beat's whole chain in frames at this tempo. Swing moves steps within the bar, never the bar.
std::size_t chainFrames(Chain chain, double bpm, double rate) noexcept HBA_NONBLOCKING;

class Sampler {
  public:
    Sampler();
    ~Sampler();
    // Never on the audio thread: the rate it plays at, 8 to 768 kHz, any other leaving it silent. Its voices' engines
    // are sized for that rate, and made again only when it changes.
    void prepare(double rate);
    void suspend() noexcept HBA_NONBLOCKING;
    void reset() noexcept HBA_NONBLOCKING;

    // One worker decodes complete banks at the prepared rate, never the audio callback. Tune, Speed and Reverse
    // are played, never rendered in.
    std::uint64_t request();
    bool publish(std::uint64_t ticket, const std::array<Audition, kPads>& audio, const Labels& labels,
                 const SoundKeys& keys = {}, KitAudio* view = nullptr);
    // An offline sampler plays another sampler's decoded bank as it is, at the rate it was decoded for, from the
    // first hit of every pad.
    bool adopt(const KitAudio& audio, const SoundKeys& keys);
    // Message thread: the beat, and the sound each pad must hold to play.
    void controls(const Beat&, const SoundKeys& expected = {});
    // Forgets the bank and silences every voice. Whether the beat is armed is the player's and the session's, so a
    // kit rebuilt, emptied or recalled leaves it as it was.
    void clear();
    // A press on the pad, at `velocity` (0..1), or its release.
    void preview(std::size_t pad, bool down, float velocity = 1.f);
    // The player's Play: it arms the beat, which plays at once on its own clock unless it follows a host whose
    // transport is stopped; armed and following, it sounds while the host runs, locked to its position. `play` false
    // disarms it.
    void beat(bool play);
    // A recalled session's armed state: armed, the beat waits for a host it follows, and plays at once without one.
    void arm(bool armed);
    void stop();
    // Whether the beat is armed.
    bool running() const;
    // The sounding step, 0 to 15, and its variation, 0 for A and 1 for B. Both are -1 while the beat is stopped.
    int step() const;
    int variation() const;
    // The tempo the beat plays at: the host's when the kit follows it and the host reports one.
    double tempo() const;
    // Offline: the frame the sounding step started on, counted from the first this sampler played; -1 before any.
    double stepStart() const;
    // Where the pad's newest voice reads, as a fraction of its file as it lies, whichever way it plays; -1 while
    // silent.
    float position(std::size_t pad) const;

    // Audio thread, before begin: whether each block must be ready before it is heard, as a live host's are. Without a
    // deadline (a host's offline render, and every print and export, which play without one) Granular lays every grain
    // at every rate, from the next control tick.
    void setDeadline(bool deadline) noexcept HBA_NONBLOCKING;
    // Audio thread. The matrix's routes and the Motion modulators' curves, from the next control tick.
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    // Audio thread. Call begin once per block, before its timestamped MIDI events, with the parameters as set; the
    // sampler plays them through the routes every control tick. Offline, the pads and the beat the editor plays are
    // silent. The matrix's Random restarts, and with it every pad's count of hits, when the host's transport or the
    // beat starts and after reset().
    void setWheel(float wheel, float macro1) noexcept HBA_NONBLOCKING;
    void begin(const Params& set, bool offline = false, const HostClock& host = {}) noexcept HBA_NONBLOCKING;
    // Channel zero is an ordinary drum hit. MPE uses 1 for the manager and 2..16 for members.
    void noteOn(std::size_t pad, float velocity, int channel = 0) noexcept HBA_NONBLOCKING;
    void noteOff(std::size_t pad, int channel = 0, float lift = 0) noexcept HBA_NONBLOCKING;
    void bend(int channel, float semitones) noexcept HBA_NONBLOCKING;
    void pressure(int channel, float amount) noexcept HBA_NONBLOCKING;
    void pressure(int channel, std::size_t pad, float amount) noexcept HBA_NONBLOCKING;
    void slide(int channel, float bipolar) noexcept HBA_NONBLOCKING;
    void sustain(int channel, bool down) noexcept HBA_NONBLOCKING;
    void resetControllers(int channel) noexcept HBA_NONBLOCKING;
    void stopMidi(int channel = 0) noexcept HBA_NONBLOCKING;
    void panic() noexcept HBA_NONBLOCKING;
    void addTo(float* l, float* r, int frames, float gain) noexcept HBA_NONBLOCKING;
    // Multi-output overload: pads routed to a connected stereo aux bus write into `aux[bus - 1]` (keeping Bus and
    // Output levels so summing all outputs nulls against Main); disabled aux buses fall back to Main.
    void addTo(float* l, float* r, int frames, float gain, const AuxOutputs& aux) noexcept HBA_NONBLOCKING;
    // Audio thread, after addTo: what the block played.
    const Report& report() const noexcept HBA_NONBLOCKING;
    // The pads set to Additive whose clips have no model yet and those set to Spectral whose clips have no measured
    // spectrum, each clip asked for once a bank; reading clears them. The message thread hands them to the worker
    // that makes them (analysePartials, measureSpectrum).
    AnalysisAsks takeAnalysisAsks();
    // Whether a pad has asked since the last take: what the audio thread checks before it wakes the message thread.
    bool analysisAsked() const noexcept HBA_NONBLOCKING;
    // After begin, on a thread that may wait (a host's offline render): makes the models of the pads set to Additive
    // that have none, so their hits play Additive from the first. Live, a hit before its model plays Classic instead.
    void makeModels();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace kd
