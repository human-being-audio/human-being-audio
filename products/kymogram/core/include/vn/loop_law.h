// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The loop window's rules, which the engine plays and the editor draws: where the window sits in the source, how
// Zero Lock moves its ends, and where the seam crossfades.
#pragma once

#include "vn/params.h"
#include "vn/sample.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace vn::loop {

inline constexpr double kFreezeGrainSeconds = 0.04; // Freeze holds a window this long, or shorter
inline constexpr double kMinLoop = static_cast<double>(kMinLoopSamples);
inline constexpr double kZeroLockMinWindow = 64.0; // shorter windows keep their ends as set
inline constexpr double kStepWalk = 0.25;          // Step walks the window on by this much of itself a pass

// A stretch of the source in samples.
struct Window {
    double a = 0.0, b = 0.0;
};

// The part of the source a key reads: the whole source, or in Slice mode the slice it plays.
inline Window region(const SampleData& s, PlayMode mode, int slice) noexcept HBA_NONBLOCKING {
    const double len = static_cast<double>(std::max(s.length, kMinLoopSamples + 1));
    if (mode != PlayMode::slice || s.sliceCount <= 0)
        return {0.0, len};
    const double lo = static_cast<double>(s.sliceStart(slice));
    return {lo, std::max(lo + kMinLoop, static_cast<double>(s.sliceEnd(slice)))};
}

// How wide Loop Length (and Freeze) make the window in `r`, in samples.
inline double width(const SampleData& s, Window r, double loopLength, bool freeze) noexcept HBA_NONBLOCKING {
    double w = std::max(kMinLoop, std::clamp(loopLength, 0.0, 1.0) * std::max(r.b - r.a, kMinLoop));
    if (freeze)
        w = std::clamp(kFreezeGrainSeconds * s.rate, kMinLoop, w);
    return w;
}

// Where Start puts the window's beginning in `r`: it travels the region less the shortest loop.
inline double startOf(Window r, double start) noexcept HBA_NONBLOCKING {
    return r.a + std::clamp(start, 0.0, 1.0) * std::max(0.0, std::max(r.b - r.a, kMinLoop) - kMinLoop);
}

// The window Start and Loop Length set in `r`, `walked` samples into Step's walk, before Zero Lock moves its ends.
inline Window window(const SampleData& s, Window r, double start, double loopLength, bool freeze,
                     double walked = 0.0) noexcept HBA_NONBLOCKING {
    const double a = startOf(r, start) + walked;
    const double b = std::min(r.b, a + width(s, r, loopLength, freeze));
    return {b - a < kMinLoop ? std::max(r.a, b - kMinLoop) : a, b};
}

// The nearest rising zero crossing to `c` within `radius` samples, or `c` when there is none.
inline double nearestRisingZero(const std::vector<float>& d, double c, int radius) noexcept HBA_NONBLOCKING {
    const int n = static_cast<int>(d.size());
    const int ci = std::clamp(static_cast<int>(std::lround(c)), 1, std::max(1, n - 1));
    for (int r = 0; r <= radius; ++r) {
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            const int i = ci + sgn * r;
            if (i < 1 || i >= n)
                continue;
            const double a = static_cast<double>(d[static_cast<std::size_t>(i - 1)]);
            const double b = static_cast<double>(d[static_cast<std::size_t>(i)]);
            if (a <= 0.0 && b > 0.0)
                return static_cast<double>(i - 1) + (a / (a - b));
            if (r == 0)
                break;
        }
    }
    return c;
}

// The window's ends moved onto rising zeros (Zero Lock), as far as an eighth of the window each, never out of
// `region` (in Slice mode a key's slice, so a locked end never reaches into the next slice's hit). An end on the
// region's own edge stays: that is where the sound or its slice starts, and moving it would cut into the attack.
inline Window zeroLocked(const SampleData& s, Window w, Window region) noexcept HBA_NONBLOCKING {
    if (w.b - w.a <= kZeroLockMinWindow || s.mips[0].empty())
        return w;
    const int radius = std::clamp(static_cast<int>((w.b - w.a) * 0.125), 4, 256);
    const Window snapped{w.a <= region.a ? region.a : std::max(region.a, nearestRisingZero(s.mips[0], w.a, radius)),
                         w.b >= region.b ? region.b : std::min(region.b, nearestRisingZero(s.mips[0], w.b, radius))};
    return snapped.b - snapped.a < kMinLoop ? w : snapped;
}

// How many samples before the window's end it fades into its start: half the window at full Crossfade, for the
// directions that jump back (Ping-Pong turns and One Shot ends, so they never do).
inline double crossfade(Window w, Direction dir, double amount) noexcept HBA_NONBLOCKING {
    const bool jumps = dir == Direction::forward || dir == Direction::reverse || dir == Direction::step;
    return jumps ? std::clamp(amount, 0.0, 1.0) * 0.5 * (w.b - w.a) : 0.0;
}

// How far Step has walked once it has played `now`, `walked` samples in: back to none where `r` has less than half the
// loop's `width` left, as a window cut much shorter there would buzz.
inline double walkOn(Window r, double start, double width, double walked, Window now) noexcept HBA_NONBLOCKING {
    const double on = walked + kStepWalk * (now.b - now.a);
    return startOf(r, start) + on + std::max(kMinLoop, 0.5 * width) > r.b ? 0.0 : on;
}

// Step's crossfade out of `now` into `next`: the shorter's, so a pass is over its fade in before it fades out.
inline double stepCrossfade(Window now, Window next, double amount) noexcept HBA_NONBLOCKING {
    return std::min(crossfade(now, Direction::step, amount), crossfade(next, Direction::step, amount));
}

inline double smoothstep(double t) noexcept HBA_NONBLOCKING {
    const double x = std::clamp(t, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

} // namespace vn::loop
