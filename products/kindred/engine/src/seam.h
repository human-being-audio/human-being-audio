// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The seam between a pad's cell and the engine that turns its file into samples.
//
// The cell (Voice in sampler.cpp) owns what a pad does whichever engine plays it: the region (core's playedRegion),
// the head (where the file is read and how fast that moves, from Start, Speed and the loop's wrap), the AHDSR,
// velocity and matched level, level, pan, the bus, choke, mute and solo, and the millisecond a retrigger crosses
// over. Classic is the cell's own band-limited tape read. Every other engine sits behind this seam and only turns
// "this file, read here, moving this fast, at this pitch" into samples: Granular, Additive and Spectral are hba/dsp's
// own engines (grain_engine.h, partial_engine.h, spectral_engine.h).
//
// What the cell hands an engine, every call (hba/dsp/sample_view.h has the contract every engine keeps):
// - view: the pad's file at the device rate (Kindred decodes every sound to it on its worker), two planes (a mono
//   file twice, which the shared engines read as one channel), with the file an octave lower at a time as its
//   levels. Additive's view also holds the clip's model, made on a worker once a pad is set to Additive; a hit struck
//   before it is made plays Classic to its end. The view is cut at End, so nothing past End sounds: forward at
//   `frames`, reversed at `first`. A loop's view carries [loopA, loopB) and its wrap: [Loop, End) forward, reversed
//   the file's frames [N - End, N - Loop) that play as [Loop, End). Once the end fades, or once End passes the head
//   of a loop, the cut stays where it was until that crossing is over.
// - head: reverse is a negative step from the region's far end.
// - rate: the output rate, the view's own in Kindred.
// - pitchRatio: 2^(tune / 12), the pad's and the kit's together, apart from the step, for everything sounding.
// - the engine's own parameters, from the pad's rows as played at the control tick.
// - at most kChunk frames. A call never spans a jump of the head: the cell splits its block at a loop's wrap, and
//   Start moves the head between calls, so an engine sees a jump only between calls and crosses over there.
// - at start, a seed from the pad and how many times it has been hit since the matrix's Random last restarted, so
//   a hit and its print draw the same numbers and successive hits draw new ones.
//
// What the cell does around it: the fade in over Fade of a hit that starts inside the sound, the fade out over Fade
// that meets End, the envelope, the levels and the pan. A one shot whose head does not move is held only while its
// key is down.
#pragma once

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/partial_engine.h>
#include <hba/dsp/sample_view.h>

#include <concepts>
#include <cstdint>

namespace kd {

using hba::dsp::LoopWrap;
using hba::dsp::SampleHead;
using hba::dsp::SampleView;

// The longest call the cell makes.
inline constexpr int kChunk = 32;

// What an engine reads the file through: the file itself, or for Additive the file and its model.
template <typename E> struct EngineView {
    using type = SampleView;
};
template <> struct EngineView<hba::dsp::PartialEngine> {
    using type = hba::dsp::PartialView;
};

template <typename E>
concept SampleEngine =
    requires(E e, const typename EngineView<E>::type& view, const SampleHead& head, double rate, double pitchRatio,
             std::uint32_t seed, const typename E::Params& params, float* left, float* right, int frames) {
        // May allocate.
        e.prepare(rate);
        // A new hit: nothing of what played before carries over.
        { e.start(view, head, rate, seed) } noexcept;
        { e.render(view, head, rate, pitchRatio, params, left, right, frames) } noexcept;
    };

} // namespace kd
