// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The modulation matrix through the engine: every destination reachable, each read when its table says
// (at the hit, every sample, or by the bus), maps exact where they must be, and everything reported.
#include "helpers.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace dt;
using namespace dt::test;
using Catch::Approx;

namespace {
Setup still() {
    Setup s;
    s.patch.routes = {};
    return s;
}
} // namespace

TEST_CASE("A full-velocity hit with the default routes is bit-identical to one without them", "[engine][modulation]") {
    Setup with;
    Setup without = still();
    const auto a = render(with, {{0, 0, 1.0f}}, 9600);
    const auto b = render(without, {{0, 0, 1.0f}}, 9600);
    CHECK(a.left == b.left);
    CHECK(a.right == b.right);
    // ...and a softer hit is moved by them.
    const auto c = render(with, {{0, 0, 0.5f}}, 9600);
    const auto d = render(without, {{0, 0, 0.5f}}, 9600);
    CHECK(maxAbsDiff(c.left, d.left) > 1.0e-3);
}

TEST_CASE("A route moves a parameter exactly as setting it there would", "[engine][modulation]") {
    // Macro 1 at 0.6 on Click (linear, reach 0.5) with an empty map: Click plays 0.48 + 0.5 x 0.6 x 0.4.
    Setup routed = still();
    routed.params[ParamId::macro1] = 0.6f;
    addRoute(routed.patch.routes, ModSource::macro1, ParamId::clickAmt, 0.4f);
    Setup set = still();
    set.params[ParamId::macro1] = 0.6f;
    set.params[ParamId::clickAmt] = static_cast<float>(0.48f + 0.5 * (0.6f * 0.4f));
    const auto a = render(routed, {{0, 0}}, 6000);
    const auto b = render(set, {{0, 0}}, 6000);
    CHECK(a.left == b.left);
    CHECK(a.right == b.right);
}

TEST_CASE("A destination read at the hit keeps the value the hit took", "[engine][modulation]") {
    // Macro 1 on Tune; the macro moves 20 ms into the first hit.
    Setup s = still();
    addRoute(s.patch.routes, ModSource::macro1, ParamId::tuneHz, 1.0f);
    s.automate = [](Params& p, int pos) { p[ParamId::macro1] = pos >= 960 ? 1.0f : 0.0f; };
    Setup flat = still();
    const auto moved = render(s, {{0, 0}, {9600, 0}}, 14400);
    const auto ref = render(flat, {{0, 0}, {9600, 0}}, 14400);
    // The first hit plays on as it started...
    std::vector<float> firstA(moved.left.begin(), moved.left.begin() + 9600);
    std::vector<float> firstB(ref.left.begin(), ref.left.begin() + 9600);
    CHECK(firstA == firstB);
    // ...the second starts an octave up.
    Engine eng;
    Setup probe = s;
    const auto r = render(probe, {{0, 0}, {9600, 0}}, 14400, &eng);
    (void)r;
    CHECK(eng.telemetry().hit.baseHz == Approx(104.0f).epsilon(1e-4));
    CHECK(eng.telemetry().played[static_cast<std::size_t>(ParamId::tuneHz)] == Approx(104.0f).epsilon(1e-4));
}

TEST_CASE("A per-sample destination follows its envelope through the hit", "[engine][modulation]") {
    // Env 2 (a blip over its first quarter) on Shape tail: it moves the hit while it plays.
    Setup s = still();
    addRoute(s.patch.routes, ModSource::env2, ParamId::envTail, -1.0f);
    Engine eng;
    s.block = 48;
    s.patch.curves[1] = hba::dsp::curves::make({{0.0f, 0.0f}, {0.5f, 1.0f}, {0.9999f, 1.0f}});
    s.params[ParamId::env2Time] = 100.0f;
    std::vector<float> played;
    Params p = s.params;
    eng.prepare(s.fs, s.block, s.factor);
    eng.setPatch(s.patch);
    eng.triggerSlot(0, 0.95f);
    std::vector<float> l(48), r(48);
    for (int b = 0; b < 100; ++b) {
        eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), 48);
        played.push_back(eng.telemetry().played[static_cast<std::size_t>(ParamId::envTail)]);
    }
    // Ramps from 0 to -100% over 50 ms (block 50), then holds.
    CHECK(played.front() == Approx(-0.02f).margin(0.002f));
    CHECK(played[24] == Approx(-0.5f).margin(0.03f));
    CHECK(played[60] == Approx(-1.0f).margin(1e-3f));
    CHECK(eng.telemetry().modPhase[1] == Approx(1.0f).margin(1e-3f));
}

TEST_CASE("A bus destination follows the newest voice", "[engine][modulation]") {
    // Velocity on Output: the bus plays the newest hit's level.
    Setup s = still();
    addRoute(s.patch.routes, ModSource::velocity, ParamId::outputDb, -1.0f);
    Engine eng;
    render(s, {{0, 0, 0.25f}}, 2000, &eng);
    CHECK(eng.telemetry().played[static_cast<std::size_t>(ParamId::outputDb)] == Approx(-3.0f).margin(1e-4f));
    render(s, {{0, 0, 0.25f}, {1000, 1, 0.75f}}, 2000, &eng);
    CHECK(eng.telemetry().played[static_cast<std::size_t>(ParamId::outputDb)] == Approx(-9.0f).margin(1e-4f));
}

TEST_CASE("Every destination is moved, audibly and within range, by a macro and by an envelope",
          "[engine][modulation]") {
    Setup base = still();
    base.params[ParamId::clickWavMix] = 0.5f;
    base.params[ParamId::outputDb] = -12.0f; // the ceiling's knee is then reachable from both sides
    const int total = 9600;
    ClickSample click;
    click.mono.assign(2000, 0.0f);
    for (std::size_t i = 0; i < click.mono.size(); ++i)
        click.mono[i] =
            static_cast<float>(std::sin(0.3 * static_cast<double>(i)) * std::exp(-0.004 * static_cast<double>(i)));

    const auto renderWith = [&](const Setup& s) {
        Engine eng;
        eng.prepare(s.fs, s.block, s.factor);
        eng.publishClickSample(click);
        return render(s, {{0, 0}}, total, &eng);
    };
    const auto ref = renderWith(base);
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        const std::string key(spec(info.param).key);
        CAPTURE(key);
        bool audible = false;
        for (const auto source : {ModSource::macro1, ModSource::env1}) {
            for (const float amount : {-1.0f, 1.0f}) {
                Setup s = base;
                s.params[ParamId::macro1] = 1.0f;
                s.params[ParamId::ceilingDb] = info.param == ParamId::ceilingDb ? -3.0f : -0.3f;
                s.params[ParamId::outputDb] = info.param == ParamId::ceilingDb ? 6.0f : -12.0f;
                addRoute(s.patch.routes, source, info.param, amount);
                Engine eng;
                eng.prepare(s.fs, s.block, s.factor);
                eng.publishClickSample(click);
                const auto out = render(s, {{0, 0}}, total, &eng);
                Setup unrouted = s;
                unrouted.patch.routes = {};
                const auto plain = renderWith(unrouted);
                for (std::size_t i = 0; i < out.left.size(); ++i)
                    REQUIRE((std::isfinite(out.left[i]) && std::isfinite(out.right[i])));
                CHECK(peakOf(out.left) <= 1.16);
                audible =
                    audible || maxAbsDiff(out.left, plain.left) > 1.0e-4 || maxAbsDiff(out.right, plain.right) > 1.0e-4;
                const float played = eng.telemetry().played[static_cast<std::size_t>(info.param)];
                CHECK(played >= static_cast<float>(info.min) - 1.0e-4f);
                CHECK(played <= static_cast<float>(info.max) + 1.0e-4f);
            }
        }
        CHECK(audible);
    }
    (void)ref;
}

TEST_CASE("Kick Stencil stays bit-exact across block sizes with every kind of source routed", "[engine][modulation]") {
    Setup s = still();
    s.params[ParamId::macro2] = 0.7f;
    s.params[ParamId::lfoMode] = static_cast<float>(LfoMode::freeRun);
    s.params[ParamId::lfoHz] = 6.0f;
    addRoute(s.patch.routes, ModSource::env1, ParamId::beaterTone, 0.4f,
             hba::dsp::maps::make({{0.0f, 0.0f, 0.5f}, {1.0f, 1.0f}}));
    addRoute(s.patch.routes, ModSource::env2, ParamId::drive, 0.5f);
    addRoute(s.patch.routes, ModSource::lfo, ParamId::outputDb, 0.2f);
    addRoute(s.patch.routes, ModSource::random, ParamId::tuneHz, 0.1f);
    addRoute(s.patch.routes, ModSource::note, ParamId::lengthMs, 0.3f);
    addRoute(s.patch.routes, ModSource::velocity, ParamId::force, 0.3f, fullVelocityMap());
    addRoute(s.patch.routes, ModSource::macro2, ParamId::disperseHz, 0.5f);
    addRoute(s.patch.routes, ModSource::macro2, ParamId::phaseRotate, 0.4f);
    const std::vector<Hit> hits{{0, 0, 0.9f}, {3000, 2, 0.4f}, {7000, 1, 0.7f}};
    s.block = 64;
    const auto a = render(s, hits, 12000);
    for (const int block : {1, 17, 500}) {
        CAPTURE(block);
        s.block = block;
        const auto b = render(s, hits, 12000);
        CHECK(b.left == a.left);
        CHECK(b.right == a.right);
    }
    CHECK(peakOf(a.left) > 0.1);
}

TEST_CASE("Random is one level per hit, Note follows the key, and both are deterministic", "[engine][modulation]") {
    Setup s = still();
    addRoute(s.patch.routes, ModSource::random, ParamId::tuneHz, 1.0f);
    Engine eng;
    render(s, {{0, 0}}, 256, &eng);
    const float first = eng.telemetry().source[static_cast<std::size_t>(ModSource::random)];
    render(s, {{0, 0}, {128, 0}}, 256, &eng);
    const float second = eng.telemetry().source[static_cast<std::size_t>(ModSource::random)];
    CHECK(first != second);
    CHECK(std::abs(first) <= 1.0f);
    Engine again;
    render(s, {{0, 0}}, 256, &again);
    CHECK(again.telemetry().source[static_cast<std::size_t>(ModSource::random)] == first);

    s.params[ParamId::keyTrack] = static_cast<float>(KeyTrackMode::chromatic);
    Engine keyed;
    keyed.prepare(48000.0, 64, 4);
    keyed.setPatch(s.patch);
    keyed.triggerMidi(48, 0.9f);
    std::vector<float> l(64), r(64);
    keyed.process(s.params, {172.0, 0.0, false}, l.data(), r.data(), 64);
    CHECK(keyed.telemetry().source[static_cast<std::size_t>(ModSource::note)] == Approx(12.0f / 36.0f));
    CHECK(keyed.telemetry().hit.note == 48);
}

TEST_CASE("The engine reports sources, routes, modulator phases and the hit as played", "[engine][modulation]") {
    Setup s;
    s.params[ParamId::lfoMode] = static_cast<float>(LfoMode::freeRun);
    s.params[ParamId::lfoHz] = 4.0f;
    s.params[ParamId::macro4] = 0.5f;
    addRoute(s.patch.routes, ModSource::macro4, ParamId::harm2, 0.5f);
    Engine eng;
    render(s, {{0, 0, 0.6f}}, 4800, &eng);
    const auto& t = eng.telemetry();
    CHECK(t.sounding);
    CHECK(t.source[static_cast<std::size_t>(ModSource::velocity)] == Approx(0.6f));
    CHECK(t.source[static_cast<std::size_t>(ModSource::macro4)] == Approx(0.5f));
    // Route 0 is Velocity on Force: 0.3025 x (0.6 - 1).
    CHECK(t.route[0] == Approx(0.3025f * -0.4f).epsilon(1e-4));
    CHECK(t.played[static_cast<std::size_t>(ParamId::force)] == Approx(1.0f - 0.121f).epsilon(1e-4));
    CHECK(t.played[static_cast<std::size_t>(ParamId::harm2)] == Approx(0.34f + 0.5f * 0.25f).epsilon(1e-4));
    CHECK(t.played[static_cast<std::size_t>(ParamId::subLevel)] == s.params[ParamId::subLevel]);
    // The LFO at 4 Hz, free-running from the reset: 4800 samples is 0.4 of a cycle (the phase at the last sample).
    CHECK(t.modPhase[2] == Approx(4.0 * 4799.0 / 48000.0).margin(1e-4));
    CHECK(t.hit.force == Approx(0.879f).epsilon(1e-4));
    CHECK(t.hit.velocity == Approx(0.6f));
    CHECK(t.hit.count == 1u);
    CHECK(t.hit.boxCutDepthDb == Approx(3.5f + 2.5f * 0.35f));
}

TEST_CASE("A disperser routed up from nothing disperses at its tune", "[engine][modulation]") {
    // Disperser at 0, Macro 1 bringing it to 50%: the all-passes must be tuned, not left at their reset.
    Setup routed = still();
    routed.params[ParamId::disperseAmt] = 0.0f;
    routed.params[ParamId::macro1] = 1.0f;
    addRoute(routed.patch.routes, ModSource::macro1, ParamId::disperseAmt, 1.0f);
    Setup set = still();
    set.params[ParamId::disperseAmt] = 0.5f;
    const auto a = render(routed, {{0, 0}}, 4800);
    const auto b = render(set, {{0, 0}}, 4800);
    CHECK(maxAbsDiff(a.left, b.left) < 1.0e-6);
}
