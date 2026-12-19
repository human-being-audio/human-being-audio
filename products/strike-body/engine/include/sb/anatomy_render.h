// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The hit's anatomy rendered and measured (sb/anatomy.h). Offline: it allocates, and must never run on the
// audio thread. A 2 s hit at 48 kHz takes a few tens of milliseconds.
//
// How it measures: each layer is rendered solo as it plays (alignment, polarity and the bus) and the sum with all
// three, a Main hit at velocity 1 with Humanize off. Each cell's level is the power in its row's band (log rows,
// 30 Hz..20 kHz) around its column's time (square-root columns), from a Hann-windowed frame centred on that time.
// Frequency reassignment places a partial: every bin of its lobe agrees on its instantaneous frequency (from the
// derivative-window spectrum), so its power lands there, one row wide however wide the bins (the body's drop, a
// shell mode). Noise and transients do not agree, so a bin's power is spread over what the frame can resolve (its
// main lobe, two of the frame's own bins) around the bin's centre: rows narrower than that share it evenly. Three
// bands keep the frames short where time matters and long where frequency does: below 300 Hz at 1/8 the rate (up
// to 170 ms frames), 300 Hz..3 kHz at 1/2 (up to 43 ms), above 3 kHz at the full rate (up to 10.7 ms). A frame is
// never longer than 1.5 x the time since the hit, so the attack is not smeared into silence before it. Left and
// right are measured and their powers averaged.
#pragma once

#include "sb/anatomy.h"
#include "sb/modulation.h"
#include "sb/params.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace sb {

// The key an anatomy carries: what it was rendered from.
std::uint64_t anatomyKey(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate);

// Renders and measures the hit (see above).
std::shared_ptr<Anatomy> renderAnatomy(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                       double sampleRate);

// The pieces, for tests and tools.
struct AnatomyRenders {
    double sampleRate = 48000.0;
    double seconds = 1.0; // the sum's -60 dB time, held to 0.1..2 s
    // Each layer (Anatomy::Layer order), left and right, from the hit's first sample (latency removed).
    std::array<std::vector<float>, Anatomy::layerCount> left, right;
};
AnatomyRenders renderAnatomyLayers(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                   double sampleRate);

// One signal measured into the grid: each cell's power (linear, mean square in its band), and the frequency of the
// strongest partial below 4 kHz per column (nullptr: not wanted).
void measureAnatomyGrid(const std::vector<float>& left, const std::vector<float>& right, double sampleRate,
                        double seconds, std::array<float, Anatomy::kColumns * Anatomy::kRows>& power,
                        std::array<float, Anatomy::kColumns>* strongestHz);

} // namespace sb
