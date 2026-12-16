// SPDX-License-Identifier: AGPL-3.0-or-later
// The seam between a pad's cell and the engine that turns its file into samples.
//
// The cell (Voice in sampler.cpp) owns what a pad does whichever engine plays it: the region (core's playedRegion),
// the head (where the file is read and how fast that moves, from Start, Speed and the loop's wrap), the AHDSR,
// velocity and matched level, level, pan, the bus, choke, mute and solo, and the millisecond a retrigger crosses
// over. Classic is the cell's own band-limited tape read. Every other engine sits behind this seam and only turns
// "this file, read here, moving this fast, at this pitch" into samples, as hba/dsp's sample engines do.
//
// What the cell hands an engine, every call:
// - view: the pad's file at the device rate (Kindred decodes every sound to it on its worker), two planes (a mono
//   file twice), with the file an octave lower at a time as its levels. An engine reads only the frames
//   [first, frames); positions are always the file's own frames. The view is cut at End, so nothing past End sounds:
//   forward at `frames`, reversed at `first`. A loop's view carries [loopA, loopB) and its wrap. Once the end fades,
//   or once End passes the head of a loop, the cut stays where it was until that crossing is over.
// - head: `position` in the file's frames, `step` the file's frames per output frame. Reverse is a negative step
//   from the region's far end; an engine reads the way std::signbit(step) says, so a held reverse head (-0) still
//   reads backwards. A step of 0 holds the head and still sounds.
// - rate: the output rate, the view's own in Kindred.
// - pitchRatio: 2^(tune / 12), the pad's and the kit's together, apart from the step, for everything sounding.
// - the engine's own parameters, read from the pad's as played at the block.
// - at most kChunk frames. A call never spans a jump of the head: the cell splits its block at a loop's wrap, and
//   Start moves the head between calls, so an engine sees a jump only between calls and crosses over there.
// - at start, a seed from the pad alone, so that every hit of a pad, live or printed, draws the same numbers.
//
// What the cell does around it: the fade in over Fade of a hit that starts inside the sound, the fade out over Fade
// that meets End, the envelope, the levels and the pan. A one shot whose head does not move is held only while its
// key is down. An engine starts each hit from silence and writes `frames` samples to each side.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>

namespace kd {

// As hba/dsp/sample_view.h holds them, which these become when it lands.
enum class LoopWrap : std::uint8_t { none, loop, pingPong };
struct SampleView {
    static constexpr int kMaxLevels = 8;
    std::array<const float*, 2> channel{};
    int channels = 0;
    std::size_t first = 0;
    std::size_t frames = 0;
    double rate = 0.0;
    float pitchHz = 0.0f;
    // In the file's frames, inside [first, frames).
    double loopA = 0.0;
    double loopB = 0.0;
    LoopWrap wrap = LoopWrap::none;
    // level[k - 1] is level k, k = 1..levels: frames >> k samples at rate / 2^k, band-limited, sample j at the file's
    // frame j 2^k.
    std::array<std::array<const float*, 2>, kMaxLevels> level{};
    int levels = 0;
};
struct SampleHead {
    double position = 0.0;
    double step = 1.0;
};

// The longest call the cell makes.
inline constexpr int kChunk = 32;

template <typename E>
concept SampleEngine =
    requires(E e, const SampleView& view, const SampleHead& head, double rate, double pitchRatio, std::uint32_t seed,
             const typename E::Params& params, float* left, float* right, int frames) {
        // May allocate.
        e.prepare(rate);
        // A new hit: nothing of what played before carries over.
        { e.start(view, head, rate, seed) } noexcept;
        { e.render(view, head, rate, pitchRatio, params, left, right, frames) } noexcept;
    };

} // namespace kd
