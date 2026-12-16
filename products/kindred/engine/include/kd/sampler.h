// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "engine.h"
#include "envelope.h"
#include <array>
namespace kd {
inline constexpr std::size_t kPads = 6;
inline constexpr std::array<int, kPads> notes{36, 38, 39, 42, 46, 43};
// Nonzero content hashes allow the worker to reuse unchanged rendered sounds.
using SoundKeys = std::array<std::array<std::uint8_t, 32>, kPads>;
// The transport and the sampler share this one 16-step pattern in pad order.
inline constexpr double beatTempo = 96;
constexpr std::array<float, kPads> beatHits(int t) noexcept HBA_NONBLOCKING {
    return {t == 0 || t == 6 || t == 10 ? 1.f : 0.f,
            t == 4 || t == 12 ? .95f : 0.f,
            t == 12 ? .6f : 0.f,
            t % 2 || t == 14 ? 0.f
            : t % 4 == 0     ? .52f
                             : .74f,
            t == 14 ? .7f : 0.f,
            t == 15 ? .8f : 0.f};
}
enum class Mode { shot, gate, loop };
enum class EditPlayback { standalone, hosted, offline };
enum class EditCue : std::uint8_t { hit, tail, seam, release, point };
struct PlayRegion {
    // Positions refer to the full rendered sample. The two ends are exclusive.
    double start = 0, end = 1, loopIn = 0, loopOut = 1;
    float smoothMs = 1;
    bool operator==(const PlayRegion&) const = default;
    bool valid() const {
        return start >= 0 && start <= loopIn && loopIn < loopOut && loopOut <= end && end <= 1 && smoothMs >= 0 &&
               smoothMs <= 20;
    }
};
struct Bounds {
    std::size_t start, end, loopIn, loopOut, seam;
    static Bounds from(const PlayRegion& r, std::size_t size, double ms) noexcept HBA_NONBLOCKING {
        auto at = [size](double fraction) {
            return static_cast<std::size_t>(fraction * static_cast<double>(size) + .5);
        };
        auto start = std::min(size - 1, at(r.start));
        auto end = std::clamp(at(r.end), start + 1, size);
        auto in = std::clamp(at(r.loopIn), start, end - 1);
        auto out = std::clamp(at(r.loopOut), in + 1, end);
        return {start, end, in, out,
                std::min(std::min(in - start, (out - in) / 4), static_cast<std::size_t>(r.smoothMs * ms + .5))};
    }
};
struct Pad {
    PlayRegion region{};
    AmpShape shape{};
    float duration = 1;
    bool independent = false, custom = false, fadeShot = false;
    bool renderChanged(const Pad& p) const {
        return tune != p.tune || independent != p.independent || (independent && duration != p.duration);
    }
    AmpShape curve() const noexcept HBA_NONBLOCKING {
        if (custom)
            return shape;
        AmpShape s;
        s.count = 4;
        s.sustain = 3;
        s.points[0] = {attack, 1, 0};
        s.points[1] = {hold, 1, 0};
        s.points[2] = {decay, sustain, 0};
        s.points[3] = {release, 0, 0};
        return s;
    }
    // A one shot is a finite performance of the AHDSR. Preserve the attack,
    // then reserve release time and let the decay reach only its actual level.
    AmpShape timedCurve(std::size_t length, double ms) const noexcept HBA_NONBLOCKING {
        auto s = curve();
        if (custom || !length)
            return s;
        auto segment = [&](std::size_t i) { return segmentFrames(s.points[i], ms); };
        auto toMs = [&](std::size_t n) { return static_cast<float>(static_cast<double>(n) / ms); };
        const auto a = std::min(segment(0), length - 1);
        const auto r = fadeShot ? std::min(segment(3), length - std::max<std::size_t>(a, 1)) : 0;
        auto room = length - a - r;
        const auto h = std::min(segment(1), room);
        room -= h;
        const auto d = std::min(segment(2), room);
        room -= d;
        const auto reached =
            segment(2) == d ? sustain : std::lerp(1.f, sustain, static_cast<float>(d) / static_cast<float>(segment(2)));
        s.points[0].ms = toMs(a);
        s.points[1].ms = toMs(h);
        s.points[2] = {toMs(d), reached, 0};
        // A 30 s file may last 60 s. Keep every editable point within its 10 s range.
        s.count = 3;
        do {
            const auto step = std::min(room, static_cast<std::size_t>(10000 * ms));
            s.points[s.count++] = {toMs(step), reached, 0};
            room -= step;
        } while (room && s.count + 1 < AmpShape::capacity);
        s.sustain = s.count;
        s.points[s.count++] = {toMs(r), 0, 0};
        return s;
    }
    float level = 1, pan = 0, tune = 0;
    float attack = 0, hold = 0, decay = 100, sustain = 1, release = 60;
    Mode mode = Mode::shot;
    int bus = 0;
    bool operator==(const Pad&) const = default;
};
// Relative frame positions for both the graph and the edit audition.
struct PadTimeline {
    AmpShape shape;
    std::array<std::size_t, AmpShape::capacity> at{};
    std::size_t keyUp{}, end{};
};
PadTimeline padTimeline(const Pad&, std::size_t length, double ms) noexcept HBA_NONBLOCKING;
struct Mix {
    std::array<Pad, kPads> pads{};
    std::array<float, 2> bus{1, 1};
    bool matchHits{};
    bool operator==(const Mix&) const = default;
};
bool validMix(const Mix& mix);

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

// Peak pairs over each visible bin. Only worker threads read the immutable source for this display.
struct WaveBin {
    float dry{}, wet{}, rms{};
    std::size_t frames{};
    std::array<float, 4> samples{}; // signed stereo pairs at sample-level zoom
};
struct PadPrint {
    static constexpr std::size_t resolution = 1800;
    std::array<WaveBin, resolution> bins{};
    float peak{}, shapedPeak{}, sourcePeak{};
    std::size_t peakAt{};
    double energy{}, sourceEnergy{};
};
PadPrint printPad(const PadAudio&, const Pad&, std::size_t first, std::size_t end, bool envelope, std::size_t keyUp,
                  bool matched = false);

class Sampler {
  public:
    Sampler();
    ~Sampler();
    void prepare(double rate);
    void suspend() noexcept HBA_NONBLOCKING;
    void reset() noexcept HBA_NONBLOCKING;

    // One worker converts complete banks, never the audio callback.
    std::uint64_t request();
    bool publish(std::uint64_t ticket, const std::array<Audition, kPads>& audio, const Mix& mix,
                 const SoundKeys& keys = {}, KitAudio* view = nullptr);
    // Message thread. Controls are independent of bank preparation. Tune is baked into the bank.
    void controls(const Mix&, const SoundKeys& expected = {});
    void clear();
    void preview(std::size_t pad, bool down);
    // One audition per gesture. Repeats run on the sample clock, never on pointer events.
    void beginEdit(std::size_t pad, EditCue cue, std::size_t point = 0);
    void endEdit();
    void cancelEdit();
    void beat(bool play);
    void stop();
    bool running() const;
    int step() const;
    float position(std::size_t pad) const;
    float envelopePosition(std::size_t pad) const;

    // Audio thread. Call begin once before processing timestamped MIDI events in each block.
    void begin(EditPlayback playback = EditPlayback::standalone) noexcept HBA_NONBLOCKING;
    void noteOn(std::size_t pad, float velocity) noexcept HBA_NONBLOCKING;
    void noteOff(std::size_t pad) noexcept HBA_NONBLOCKING;
    void panic() noexcept HBA_NONBLOCKING;
    void addTo(float* l, float* r, int frames, float gain) noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace kd
