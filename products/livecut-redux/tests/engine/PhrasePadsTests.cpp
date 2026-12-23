// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/Cutter.h"
#include "engine/PhrasePads.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <memory>
#include <vector>

using namespace livecut::engine;

namespace {
using P = lc::ParamId;
constexpr int beatFrames = 24000, barFrames = 4 * beatFrames;

// Where each step of the second bar starts, in beats into it, with a pad held from the first.
std::vector<double> steps(const lc::Params& params) {
    auto cutter = std::make_unique<Cutter>();
    cutter->prepare(48000);
    auto pads = std::make_unique<PhrasePads>();
    pads->prepare(48000);
    pads->configure(params);
    std::vector<double> starts;
    int cursor = -1;
    for (int frame = 0; frame < 2 * barFrames; ++frame) {
        const double beat = static_cast<double>(frame % barFrames) / beatFrames;
        pads->render(*cutter, {}, frame, beat, 1.0 / beatFrames, 4, {.pad = 0, .strike = 1, .held = true});
        if (frame >= barFrames && pads->cursor != cursor)
            starts.push_back(beat);
        cursor = pads->cursor;
    }
    return starts;
}
} // namespace

TEST_CASE("Free pads swing as far as Swing goes, and Scatter keeps every step in order", "[pads][swing]") {
    const float swing = GENERATE(.5f, .55f, .6f, .65f, .7f, .75f);
    const float scatter = GENERATE(0.f, .5f, 1.f);
    CAPTURE(swing, scatter);
    auto p = lc::Params::defaults();
    p.set(P::padMode, 1);
    p.set(P::padClock, 2);
    p.set(P::swing, swing);
    p.set(P::padScatter, scatter);
    for (int seed = 1; seed <= 8; ++seed) {
        CAPTURE(seed);
        p.set(P::seed, static_cast<float>(seed));
        const auto starts = steps(p);
        REQUIRE(starts.size() == 16);
        for (std::size_t i = 0; i < 16; ++i) {
            CAPTURE(i);
            const double straight = .25 * static_cast<double>(i);
            const double late = (static_cast<double>(swing) - .5) * (i % 4 == 0 ? 0. : i % 4 == 2 ? 1. : .5);
            const double drift = starts[i] - straight - late;
            CHECK(std::abs(drift) <= (i % 4 == 0 ? 0. : .06 * static_cast<double>(scatter)) + 1.0 / beatFrames);
            // An off-beat eighth never lands past the place full swing gives it.
            CHECK(starts[i] <= straight + .25 + 1.0 / beatFrames);
            if (i > 0)
                CHECK(starts[i] - starts[i - 1] > .01);
        }
    }
}
