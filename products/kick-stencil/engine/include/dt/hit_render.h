// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The hit picture rendered and measured (dt/hit.h). Offline: it allocates and starts threads, and must never run
// on the audio thread. A hit at 48 kHz takes a few tens of milliseconds.
//
// What it renders: the next hit as Strike plays it (the active slot at full velocity, Humanize, the sequencer and
// the reference sub off), through the whole chain at the Quality set, three times on parallel threads: the sum; the
// core alone (Click band at 0, and no route to it or to Click); the impact alone (Sub and Body at 0, Drive at 0, and
// no route to them). Each is measured on the studio's hit grid (hba::dsp::hit::measure), the core with its
// strongest partial per column.
#pragma once

#include "dt/engine.h"
#include "dt/hit.h"
#include "dt/patch.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace dt {

// The key a picture carries: what it was rendered from. `clickVersion` names the click sample (0: none).
std::uint64_t hitKey(const Params& params, const Patch& patch, double sampleRate, std::uint64_t clickVersion);

// Renders and measures the hit (see above).
std::shared_ptr<HitPicture> renderHit(const Params& params, const Patch& patch, const ClickSample* click,
                                      double sampleRate, std::uint64_t key);

// The renders, for tests and tools: each layer (HitPicture::Layer order), left and right, from the hit's first
// sample (latency removed), all the same length.
struct HitRenders {
    double sampleRate = 48000.0;
    double seconds = 1.0; // the sum's -60 dB time, held to 0.1..2 s
    std::array<std::vector<float>, HitPicture::layerCount> left, right;
};
HitRenders renderHitLayers(const Params& params, const Patch& patch, const ClickSample* click, double sampleRate);

// The sum alone, `seconds` long from the hit's first sample: what Mutate measures a variation by.
void renderHitSum(const Params& params, const Patch& patch, const ClickSample* click, double sampleRate, double seconds,
                  std::vector<float>& left, std::vector<float>& right);

// Runs the jobs side by side, each on a thread of its own (the first on the caller's; one whose thread cannot start
// runs on the caller's too), and returns once every one has finished. What a job throws is rethrown here after
// every thread has joined (the first, if several throw), so nothing unwinds past a running thread.
void runTogether(std::vector<std::function<void()>> jobs);

} // namespace dt
