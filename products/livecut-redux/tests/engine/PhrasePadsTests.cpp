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

TEST_CASE("A place that moves over a step though the host plays on clocks each step once, and the bar", "[pads]") {
    // By an eighth of a beat, back or on, just past or just before a step inside the bar or the next bar's line.
    const auto by = GENERATE(-.125, .125);
    const auto line = GENERATE(1.25, 4.0);
    CAPTURE(by, line);
    auto cutter = std::make_unique<Cutter>();
    cutter->prepare(48000);
    auto pads = std::make_unique<PhrasePads>();
    pads->prepare(48000);
    auto p = lc::Params::defaults();
    p.set(P::padMode, 1);
    p.set(P::padLaunch, 3); // on the bar
    pads->configure(p);
    constexpr double step = 1.0 / beatFrames;
    const auto moveAt = line + (by < 0 ? .02 : -.02);
    std::vector<int> cursors;
    auto beat = 0.0;
    auto moved = false, launched = true;
    for (int frame = 0; frame < 2 * barFrames; ++frame, beat += step) {
        if (!moved && beat >= moveAt) {
            moved = true;
            beat += by;
            pads->moveBy(by);
        }
        const auto into = beat - 4.0 * std::floor((beat + .5 * step) / 4.0);
        // A second pad pressed before the first bar's end waits for the line.
        const PadInput key{.pad = beat > 3.8 ? 1 : -1, .strike = 1, .held = true};
        pads->render(*cutter, {}, frame, into, step, 4, key);
        if (pads->cursor >= 0 && (cursors.empty() || cursors.back() != pads->cursor))
            cursors.push_back(pads->cursor);
        if (beat > 4.2)
            launched &= pads->active == 1;
    }
    CHECK(launched);
    REQUIRE(cursors.size() >= 15);
    for (std::size_t i = 0; i < cursors.size(); ++i)
        CHECK(cursors[i] == static_cast<int>(i % 16));
}

TEST_CASE("Pads turned on after the place moved back start on the next step", "[pads]") {
    auto cutter = std::make_unique<Cutter>();
    cutter->prepare(48000);
    auto pads = std::make_unique<PhrasePads>();
    pads->prepare(48000);
    auto p = lc::Params::defaults();
    pads->configure(p);
    pads->moveBy(-.5);
    p.set(P::padMode, 1);
    pads->configure(p);
    pads->render(*cutter, {}, 0, 0.0, 1.0 / beatFrames, 4, {});
    CHECK(pads->cursor == 0);
    pads->render(*cutter, {}, 1, .25, 1.0 / beatFrames, 4, {});
    CHECK(pads->cursor == 1);
}

TEST_CASE("A moved transport keeps the pad a player latched, and no other", "[pads]") {
    const int trigger = GENERATE(0, 1, 2); // Hold, Latch, Once
    const bool keyDown = GENERATE(false, true);
    CAPTURE(trigger, keyDown);
    auto cutter = std::make_unique<Cutter>();
    cutter->prepare(48000);
    auto pads = std::make_unique<PhrasePads>();
    pads->prepare(48000);
    auto p = lc::Params::defaults();
    p.set(P::padMode, 1);
    p.set(P::padTrigger, static_cast<float>(trigger));
    p.set(P::play, static_cast<float>(lc::Play::held)); // no Auto pad
    pads->configure(p);
    constexpr double step = 1.0 / beatFrames;
    int frame = 0;
    const auto play = [&](double from, double beats, const PadInput& key) {
        for (int i = 0; i < static_cast<int>(beats * beatFrames); ++i, ++frame)
            pads->render(*cutter, {}, frame, from + i * step, step, 4, key);
    };
    const PadInput down{.pad = 3, .strike = 1, .held = true}, up{};
    const auto& after = keyDown ? down : up;
    play(0.5, 0.5, down);
    REQUIRE(pads->active == 3);
    play(1.0, 0.25, after);

    pads->resync(frame);
    CHECK(pads->active == -1); // nothing sounds from before the move
    play(1.25, 0.5, after);
    // Latched, it plays on; a held key plays again; one let go of has nothing to play.
    CHECK(pads->active == (trigger == 1 || keyDown ? 3 : -1));
    // The latched pattern began on the bar's third step, and goes on from there as if the place had not moved.
    CHECK(pads->cursor == (trigger == 1 ? 4 : keyDown ? 1 : -1));

    pads->reset(frame); // a fresh start holds nothing
    play(0.0, 0.5, up);
    CHECK(pads->active == -1);
}

TEST_CASE("A latched pad being let go of, or not yet started, stays so when the transport moves", "[pads]") {
    auto cutter = std::make_unique<Cutter>();
    cutter->prepare(48000);
    auto pads = std::make_unique<PhrasePads>();
    pads->prepare(48000);
    auto p = lc::Params::defaults();
    p.set(P::padMode, 1);
    p.set(P::padTrigger, 1);
    p.set(P::padLaunch, 3);  // on the bar
    p.set(P::padRelease, 3); // on the bar
    p.set(P::play, static_cast<float>(lc::Play::held));
    pads->configure(p);
    constexpr double step = 1.0 / beatFrames;
    int frame = 0;
    const auto play = [&](double from, double beats, const PadInput& key) {
        for (int i = 0; i < static_cast<int>(beats * beatFrames); ++i, ++frame)
            pads->render(*cutter, {}, frame, from + i * step, step, 4, key);
    };
    play(1.0, 0.5, {.pad = 3, .strike = 1, .held = true});
    REQUIRE(pads->active == -1);
    pads->resync(frame);
    play(3.5, 0.25, {});
    CHECK(pads->active == -1);
    play(0.0, 0.5, {});
    CHECK(pads->active == 3); // the press before the move starts on the bar line after it

    play(0.5, 0.5, {.pad = 3, .strike = 2, .held = true}); // turned off, from the next bar
    pads->resync(frame);
    play(2.0, 0.5, {});
    CHECK(pads->active == -1);
}
