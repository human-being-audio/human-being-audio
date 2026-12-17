// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "engine.h"
#include "envelope.h"
#include <kd/modulation.h>
#include <kd/params.h>
#include <kd/telemetry.h>

#include <array>
#include <cstdint>
#include <vector>
namespace kd {
// Kick, snare, clap, closed hat, open hat and tom, then three Flex pads that hold any family.
inline constexpr std::size_t kPads = kPadCount, kFlex = 6, kSteps = 16, kLabels = 17, kChokeGroups = 4;
inline constexpr std::uint8_t kOtherDrum = 6;
// Nonzero content hashes allow the worker to reuse unchanged rendered sounds.
using SoundKeys = std::array<std::array<std::uint8_t, 32>, kPads>;
// A step's velocity is 1 to 127. Zero is a rest.
struct Pattern {
    std::array<std::array<std::uint8_t, kSteps>, kPads> steps{};
    bool operator==(const Pattern&) const = default;
};
enum class Chain : std::uint8_t { a, b, ab, aaab };
constexpr std::size_t chainBars(Chain c) noexcept HBA_NONBLOCKING {
    return c == Chain::aaab ? 4 : c == Chain::ab ? 2 : 1;
}
// 0 plays A and 1 plays B in this bar of the chain.
constexpr std::size_t variationAt(Chain c, std::size_t bar) noexcept HBA_NONBLOCKING {
    return c == Chain::b ? 1 : c == Chain::ab ? bar % 2 : c == Chain::aaab ? (bar % 4 == 3 ? 1 : 0) : 0;
}
// Swing delays every off sixteenth, from straight at 0 to a 75 % shuffle at 1.
constexpr double stepBeats(std::size_t step, float swing) noexcept HBA_NONBLOCKING {
    const double share = .5 + .25 * static_cast<double>(swing);
    return .5 * (step % 2 ? 1 - share : share);
}
Pattern defaultPattern(bool b);
// The kit's beat: what the sampler plays besides its parameters.
struct Beat {
    std::array<Pattern, 2> patterns{defaultPattern(false), defaultPattern(true)};
    Chain chain = Chain::a;
    bool operator==(const Beat&) const = default;
};
bool validBeat(const Beat&);
// Each pad's model label (Library.h's kRoles): the first six pads their own, a Flex pad that of the sound it holds.
// Level matching aims each hit at its label's loudness.
using Labels = std::array<std::uint8_t, kPads>;
Labels defaultLabels();
bool validLabels(const Labels&);
// Solo wins: while any pad is soloed, exactly the soloed pads sound, muted or not.
bool audible(const Params&, std::size_t pad) noexcept HBA_NONBLOCKING;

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
    int choke = 0, bus = 0;
    // The sample engines' rows, in hba::core::SampleField's order.
    std::array<float, hba::core::kSampleFieldCount> rows{};
    static PadPlay of(const Params& played, std::size_t pad, double rate) noexcept HBA_NONBLOCKING;
};

// The routes and the Motion modulators' curves a kit plays with.
struct Modulation {
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
};

// The host's transport as a block starts: its tempo (0 when it reports none), its position in quarter notes, and
// whether it runs.
struct HostClock {
    double bpm = 0;
    double ppq = 0;
    bool playing = false;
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
// One full-velocity hit of a pad as the kit plays it, through the same sampler and its routes, with its level, pan and
// bus level but not the output level, muted or not: interleaved stereo at the prepared rate. It is the pad's first hit
// since the matrix's Random restarted. Gate and Loop pads release after regionFrames.
std::vector<float> renderPad(const PadAudio&, const Params&, std::size_t pad, const Modulation& = {});
// The beat's whole chain in frames at this tempo. Swing moves steps within the bar, never the bar.
std::size_t chainFrames(Chain chain, double bpm, double rate) noexcept HBA_NONBLOCKING;

class Sampler {
  public:
    Sampler();
    ~Sampler();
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
    void clear();
    void preview(std::size_t pad, bool down);
    void beat(bool play);
    void stop();
    bool running() const;
    // The sounding step, 0 to 15, and its variation, 0 for A and 1 for B. Both are -1 while the beat is stopped.
    int step() const;
    int variation() const;
    // The tempo the beat plays at: the host's when the kit follows it and the host reports one.
    double tempo() const;
    // Where the pad's newest voice reads, as a fraction of its file in the order it plays (mirrored when reversed);
    // -1 while silent.
    float position(std::size_t pad) const;

    // Audio thread. The matrix's routes and the Motion modulators' curves, from the next control tick.
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    // Audio thread. Call begin once per block, before its timestamped MIDI events, with the parameters as set; the
    // sampler plays them through the routes every control tick. Offline, the pads and the beat the editor plays are
    // silent. The matrix's Random restarts, and with it every pad's count of hits, when the host's transport or the
    // beat starts and after reset().
    void begin(const Params& set, bool offline = false, const HostClock& host = {}) noexcept HBA_NONBLOCKING;
    void noteOn(std::size_t pad, float velocity) noexcept HBA_NONBLOCKING;
    void noteOff(std::size_t pad) noexcept HBA_NONBLOCKING;
    void panic() noexcept HBA_NONBLOCKING;
    void addTo(float* l, float* r, int frames, float gain) noexcept HBA_NONBLOCKING;
    // Audio thread, after addTo: what the block played.
    const Report& report() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace kd
