// SPDX-License-Identifier: GPL-3.0-or-later
// What every sample engine (hba/dsp/grain_engine.h, spectral_engine.h, partial_engine.h) is handed: the file, the
// loop being played, and where it is read and how fast that moves. The caller owns the region, the loop and the
// head; an engine only turns "this file, read here, moving this fast, at this pitch" into samples. That is what
// lets a rack cell and a keyboard voice both use one engine.
//
// Every engine has the same calls:
//   prepare(maxRate)                                         sizes everything for output rates up to maxRate; may
//                                                            allocate
//   start(view, head, rate, seed)                            a new hit from silence: nothing before it carries over;
//                                                            every random draw comes from `seed` alone
//   render(view, head, rate, pitchRatio, params, left, right, frames)
//                                                            writes `frames` samples; right == nullptr renders one
//                                                            channel (a stereo view's two folded to their middle)
// `rate` is the output rate of the call and may change from call to call. At pitchRatio 1 the file sounds at its
// recorded pitch whatever view.rate and rate are: a grain or frame reads view.rate / rate * pitchRatio file frames
// per output sample. head.step is the caller's: file frames per output sample, the two rates already folded in.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hba::dsp {

// How the caller's loop repeats: not at all, from loopB back to loopA, or back and forth between them.
enum class LoopWrap : std::uint8_t { none, loop, pingPong };

// A file in memory: one or two channels at its own rate.
// How long a read the caller's move excluded fades for, and so how long frames given up must stay readable.
inline constexpr double kSampleCrossSeconds = 0.004;

struct SampleView {
    static constexpr int kMaxLevels = 8;

    std::array<const float*, 2> channel{};
    int channels = 0;
    // An engine reads only the frames [first, frames), and both may move between calls (a one shot cut at End:
    // forward at `frames`, reversed at `first`). Positions are always the file's own frames. A read already sounding
    // keeps the bounds and loop it began with, and fades over kSampleCrossSeconds when a move excludes it, so frames a
    // move gives up must stay as they were for that long while `channel` is unchanged; a new `channel` is a new file,
    // read only inside its own bounds from that call on.
    std::size_t first = 0;
    std::size_t frames = 0;
    double rate = 0.0;
    // The file's root pitch where it has one, else 0.
    float pitchHz = 0.0f;
    // The loop the caller is playing, inside [first, frames). Once the head is in it no read sounds file outside it:
    // where the loop is longer than a grain or a frame, the engine lays them so its own overlap is the seam's
    // crossfade; where it is shorter, reads continue round it (periodically, or mirrored for pingPong).
    double loopA = 0.0;
    double loopB = 0.0;
    LoopWrap wrap = LoopWrap::none;
    // Optional octave levels, band-limited by the caller: level[k - 1] is level k (k = 1..levels), each channel's
    // frames >> k at rate / 2^k, its sample j at level-0 frame j * 2^k with no delay, low-passed below rate / 2^(k+1)
    // and made from no frames further than SampleReader::kLevelReach * 2^k from that frame (each octave halved from
    // the one above by a linear-phase low-pass reaching no more than kLevelReach of its own samples does that). They
    // may be made from the whole file: a read takes no level sample made from frames outside [first, frames), or the
    // loop it folds in, so a cut or a loop is as exact with levels as without. Positions stay in level-0 frames. An
    // engine reading faster than the file reads the level that brings the read nearest to one frame a sample.
    std::array<std::array<const float*, 2>, kMaxLevels> level{};
    int levels = 0;
};

// The frames a read may take: a view's [first, frames), or those a sounding grain began with.
struct SampleBounds {
    std::size_t first = 0;
    std::size_t frames = 0;
};

inline SampleBounds boundsOf(const SampleView& view) noexcept HBA_NONBLOCKING { return {view.first, view.frames}; }

// Where the sound is read and how fast that moves, in the file's frames per output sample. Zero holds (a freeze);
// negative reads backwards, and so does -0: a held reverse head keeps reading backwards. The caller moves it, wraps
// it at a loop and may jump it between calls; an engine never writes it.
struct SampleHead {
    double position = 0.0;
    double step = 1.0;
};

// Whether a view has anything an engine can read.
inline bool readable(const SampleView& view) noexcept HBA_NONBLOCKING {
    return view.channels >= 1 && view.channels <= 2 && view.channel[0] != nullptr &&
           (view.channels == 1 || view.channel[1] != nullptr) && view.frames > view.first && view.rate > 0.0 &&
           std::isfinite(view.rate);
}

// +1 forwards, -1 backwards: the sign of the step, -0 included. Read from its bits: Windows' std::signbit calls into
// the C runtime, which a nonblocking function may not.
inline int readDirection(const SampleHead& head) noexcept HBA_NONBLOCKING {
    return std::bit_cast<std::uint64_t>(head.step) >> 63u ? -1 : 1;
}

// A side's samples: a mono view's one channel for both.
inline const float* side(const SampleView& view, int c) noexcept HBA_NONBLOCKING {
    return view.channel[static_cast<std::size_t>(c > 0 && view.channels > 1 ? 1 : 0)];
}

// The loop as the reads honour it: [loopA, loopB) clipped to the view, or empty.
struct LoopSpan {
    double a = 0.0;
    double b = 0.0;
    LoopWrap wrap = LoopWrap::none;
    double length() const noexcept HBA_NONBLOCKING { return b - a; }
    bool active() const noexcept HBA_NONBLOCKING { return wrap != LoopWrap::none && b - a > 0.0; }
};

inline LoopSpan loopSpan(const SampleView& view) noexcept HBA_NONBLOCKING {
    LoopSpan s;
    if (view.wrap == LoopWrap::none || !std::isfinite(view.loopA) || !std::isfinite(view.loopB))
        return s;
    s.a = std::max(view.loopA, static_cast<double>(view.first));
    s.b = std::min(view.loopB, static_cast<double>(view.frames));
    s.wrap = s.b - s.a >= 1.0 ? view.wrap : LoopWrap::none;
    return s;
}

// Where pingPong turns: half a frame inside each end, where the loop's first and last frames meet their own
// reflections. The reader's taps turn there too, so a read is symmetric about the turn and a head turning there
// has no corner, and a loop of whole frames reads only its own (nothing at or past b, nor past End when it ends there).
inline constexpr double kPingPongTurn = 0.5;

// Whether the head is inside the loop (its ends included, and for pingPong where it turns), so the reads keep to it.
inline bool inLoop(const LoopSpan& loop, double position) noexcept HBA_NONBLOCKING {
    const double from = loop.wrap == LoopWrap::pingPong ? loop.a - kPingPongTurn : loop.a;
    return loop.active() && position >= from - 1.0e-6 && position <= loop.b + 1.0e-6;
}

// A position folded into the loop: round it for loop, mirrored where it turns for pingPong.
inline double foldIntoLoop(const LoopSpan& loop, double position) noexcept HBA_NONBLOCKING {
    if (!loop.active() || !std::isfinite(position))
        return position;
    const double length = loop.length();
    if (loop.wrap == LoopWrap::loop) {
        double x = std::fmod(position - loop.a, length);
        if (x < 0.0)
            x += length;
        return loop.a + x;
    }
    const double from = loop.a - kPingPongTurn;
    double x = std::fmod(position - from, 2.0 * length);
    if (x < 0.0)
        x += 2.0 * length;
    return from + (x <= length ? x : 2.0 * length - x);
}

} // namespace hba::dsp
