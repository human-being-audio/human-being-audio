// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using Catch::Approx;
using namespace hba::dsp;

TEST_CASE("hba::dsp::Curve evaluates periodic shapes and tensions cleanly", "[dsp][curve]") {
    const Curve sine = curves::sine();
    REQUIRE(sine.count == 2);
    CHECK(evaluate(sine, 0.0) == Approx(0.0f).margin(1e-5f));
    CHECK(evaluate(sine, 0.25) == Approx(1.0f).margin(1e-5f));
    CHECK(evaluate(sine, 0.5) == Approx(0.0f).margin(1e-5f));
    CHECK(evaluate(sine, 0.75) == Approx(-1.0f).margin(1e-5f));
    CHECK(evaluate(sine, 1.25) == Approx(1.0f).margin(1e-5f));
    CHECK(evaluate(sine, -0.25) == Approx(-1.0f).margin(1e-5f));

    const Curve sq = curves::square();
    CHECK(evaluate(sq, 0.0) == Approx(1.0f));
    CHECK(evaluate(sq, 0.49) == Approx(1.0f));
    CHECK(evaluate(sq, 0.5) == Approx(-1.0f));
    CHECK(evaluate(sq, 0.99) == Approx(-1.0f));

    // Line tension: negative rises above linear midpoint, positive sags below it.
    Curve bent = curves::make({{0.0f, -1.0f, -0.5f, Segment::line}, {0.5f, 1.0f, 0.5f, Segment::line}});
    CHECK(evaluate(bent, 0.25) > 0.0f);
    CHECK(evaluate(bent, 0.75) > 0.0f);

    // Tension t bends a line segment to x^(8^t): t = 1 is x^8, t = -1 is x^(1/8), t = 0.5 is x^(2*sqrt 2).
    for (const float t : {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f}) {
        for (const float x : {0.1f, 0.5f, 0.9f}) {
            CHECK(hba::dsp::detail::segmentShape(Segment::line, t, x) ==
                  Approx(std::pow(x, std::pow(8.0f, t))).epsilon(1e-5));
        }
    }
}

TEST_CASE("Double precision covers smooth wraps, line tension and exact hold boundaries", "[dsp][curve][precision]") {
    const auto sine = curves::sine();
    for (double phase : {-0.123456789, 0.123456789, 0.623456789, 1.123456789})
        CHECK(std::abs(evaluatePrecise(sine, phase) - std::sin(kTwoPi * phase)) < 1.0e-14);

    const auto bent = curves::make({{0.25f, -0.78f, 0.43f}, {0.75f, 0.61f}});
    const double exponent = std::pow(8.0, 0.43f);
    const double a = -0.78f, b = 0.61f;
    const double t = 0.8123456789;
    CHECK(std::abs(evaluatePrecise(bent, 0.25 + 0.5 * t) - (a + (b - a) * std::pow(t, exponent))) < 1.0e-14);
    CHECK(evaluatePrecise(curves::square(), std::nextafter(0.5, 0.0)) == 1.0);
    CHECK(evaluatePrecise(curves::square(), 0.5) == -1.0);
}

TEST_CASE("hba::dsp::Curve edit helpers preserve ordering, bounds and capacity", "[dsp][curve]") {
    Curve c;
    CHECK(evaluate(c, 0.3) == Approx(0.0f));

    REQUIRE(addPoint(c, {0.5f, 0.25f}) == 0);
    REQUIRE(addPoint(c, {0.1f, -0.5f}) == 0);
    REQUIRE(addPoint(c, {0.9f, 0.75f}) == 2);
    REQUIRE(c.count == 3);
    CHECK(c.points[0].x == Approx(0.1f));
    CHECK(c.points[1].x == Approx(0.5f));
    CHECK(c.points[2].x == Approx(0.9f));

    const CurvePoint moved = movePoint(c, 1, 0.99f, 2.0f);
    CHECK(moved.x < c.points[2].x);
    CHECK(moved.y == Approx(1.0f));

    removePoint(c, 1);
    removePoint(c, 0);
    REQUIRE(c.count == 1);
    removePoint(c, 0);
    REQUIRE(c.count == 1);

    Curve full;
    for (int i = 0; i < kMaxCurvePoints; ++i) {
        CHECK(addPoint(full, {static_cast<float>(i) / static_cast<float>(kMaxCurvePoints), 0.0f}) >= 0);
    }
    CHECK(addPoint(full, {0.5f, 0.0f}) == -1);
}

TEST_CASE("hba::dsp::lane_math is deterministic and bounded", "[dsp][curve]") {
    CHECK(laneHash(1U) == laneHash(1U));
    CHECK(laneHash(1U) != laneHash(2U));

    for (int lane = 0; lane < 4; ++lane) {
        for (int step = 0; step < kLaneStepsPerCycle; ++step) {
            const double v = laneStepValue(lane, step);
            CHECK(v >= -1.0);
            CHECK(v <= 1.0);
        }
    }

    CHECK(lanePhase(0.0, 4.0, 0.0) == Approx(0.0));
    CHECK(lanePhase(1.0, 4.0, 90.0) == Approx(0.5));
    CHECK(lanePhase(-1.0, 4.0, 0.0) == Approx(0.75));

    CHECK(laneWaveform(LaneWaveform::sine, 0.25, 0) == Approx(1.0));
    CHECK(laneWaveform(LaneWaveform::triangle, 0.25, 0) == Approx(1.0));
    CHECK(laneWaveform(LaneWaveform::triangle, 0.75, 0) == Approx(-1.0));
    CHECK(laneWaveform(LaneWaveform::rampUp, 0.5, 0) == Approx(0.0));
    CHECK(laneWaveform(LaneWaveform::rampDown, 0.5, 0) == Approx(0.0));
    CHECK(laneWaveform(LaneWaveform::square, 0.25, 0) == Approx(1.0));
    CHECK(laneWaveform(LaneWaveform::square, 0.75, 0) == Approx(-1.0));
}

TEST_CASE("hba::dsp shared lane router handles follow chains, loops, Free Hz inheritance, and all 5 modes",
          "[dsp][curve]") {
    std::array<LaneConfig, 4> lanes{};
    std::array<Curve, 4> curves{};
    curves.fill(curves::sine());

    // Lane 0: Free 0.5 Hz, RampUp. Lane 1 follows Lane 0 at x2 (1.0 Hz) with default Sync mode -> inherits Free!
    lanes[0] = {true, 3, 0.0, 1.0, static_cast<int>(LaneWaveform::rampUp), 0, 3, LaneMode::freeRun, 0.5};
    lanes[1] = {true, 5, 90.0, 0.5, static_cast<int>(LaneWaveform::square), 1, 4, LaneMode::sync, 0.2};
    // Lane 2 follows Lane 3 and Lane 3 follows Lane 2 -> cycle guard falls back to self.
    lanes[2] = {true, 4, 0.0, 1.0, static_cast<int>(LaneWaveform::sine), 4, 3, LaneMode::oneShot, 0.5};
    lanes[3] = {true, 4, 0.0, 1.0, static_cast<int>(LaneWaveform::sine), 3, 3, LaneMode::retrig, 0.5};

    CHECK(resolveLaneSource(lanes, 0) == 0);
    CHECK(resolveLaneSource(lanes, 1) == 0);
    CHECK(resolveLaneSource(lanes, 2) == 2);
    CHECK(resolveLaneSource(lanes, 3) == 3);

    CHECK(resolveLaneMode(lanes, 1) == LaneMode::freeRun);
    CHECK(resolveLaneMode(lanes, 2) == LaneMode::oneShot);
    CHECK(resolveLaneRateHz(lanes, 0) == Approx(0.5));
    CHECK(resolveLaneRateHz(lanes, 1) == Approx(1.0));

    // At freeSec = 0.5: lane 0 phase = 0.25 (rampUp -> -0.5); lane 1 phase = (0.5*1.0 + 0.25) = 0.75 (rampUp -> +0.5).
    const LaneClock clk{10.0, 3.0, 0.5, 0.25};
    CHECK(resolveLanePhase(lanes, 0, clk) == Approx(0.25));
    CHECK(resolveLanePhase(lanes, 1, clk) == Approx(0.75));
    CHECK(evaluateLaneOutput(lanes, curves, 0, clk) == Approx(-0.5));
    CHECK(evaluateLaneSend(lanes, curves, 1, clk, 0.8) == Approx(0.5 * 0.5 * 0.8));

    // One-shot clamps at end of cycle without wrapping.
    CHECK(resolveLanePhase(lanes, 2, clk) == Approx(1.0 - 1.0e-6));
    // Retrig uses notePpq (3.0 / 2.0 = 1.5 -> 0.5).
    CHECK(resolveLanePhase(lanes, 3, clk) == Approx(0.5));

    // Free R leader: follower inherits freeRetrig and tracks noteSec.
    lanes[0].mode = LaneMode::freeRetrig;
    CHECK(resolveLaneMode(lanes, 1) == LaneMode::freeRetrig);
    CHECK(resolveLanePhase(lanes, 1, clk) == Approx(0.5));

    // Tempo-synced leader: Free / Free R followers inherit the leader's tempo clock domain.
    lanes[0].mode = LaneMode::sync;
    lanes[1].mode = LaneMode::freeRun;
    CHECK(resolveLaneMode(lanes, 1) == LaneMode::sync);
    lanes[1].mode = LaneMode::freeRetrig;
    CHECK(resolveLaneMode(lanes, 1) == LaneMode::retrig);
    lanes[0].mode = LaneMode::oneShot;
    lanes[1].mode = LaneMode::freeRun;
    CHECK(resolveLaneMode(lanes, 1) == LaneMode::oneShot);
}

TEST_CASE("hba::dsp lane followers inherit a retriggering leader's mode symmetrically in both clock domains",
          "[dsp][curve]") {
    std::array<LaneConfig, 2> lanes{};
    lanes[1].follow = 1;
    const auto followerMode = [&](LaneMode leader, LaneMode own) {
        lanes[0].mode = leader;
        lanes[1].mode = own;
        return resolveLaneMode(lanes, 1);
    };

    // Tempo domain: a Retrig or 1-Shot leader takes its follower with it; a Sync leader leaves the
    // follower's own mode alone.
    for (const LaneMode own : {LaneMode::sync, LaneMode::retrig, LaneMode::oneShot}) {
        INFO("follower mode " << static_cast<int>(own));
        CHECK(followerMode(LaneMode::sync, own) == own);
        CHECK(followerMode(LaneMode::retrig, own) == LaneMode::retrig);
        CHECK(followerMode(LaneMode::oneShot, own) == LaneMode::oneShot);
    }
    // Free domain: the same rule.
    for (const LaneMode own : {LaneMode::freeRun, LaneMode::freeRetrig}) {
        INFO("follower mode " << static_cast<int>(own));
        CHECK(followerMode(LaneMode::freeRun, own) == own);
        CHECK(followerMode(LaneMode::freeRetrig, own) == LaneMode::freeRetrig);
    }

    // Across domains the follower takes the leader's clock domain and keeps whether it retriggers.
    CHECK(followerMode(LaneMode::sync, LaneMode::freeRun) == LaneMode::sync);
    CHECK(followerMode(LaneMode::sync, LaneMode::freeRetrig) == LaneMode::retrig);
    CHECK(followerMode(LaneMode::retrig, LaneMode::freeRun) == LaneMode::retrig);
    CHECK(followerMode(LaneMode::oneShot, LaneMode::freeRetrig) == LaneMode::oneShot);
    CHECK(followerMode(LaneMode::freeRun, LaneMode::sync) == LaneMode::freeRun);
    CHECK(followerMode(LaneMode::freeRun, LaneMode::retrig) == LaneMode::freeRetrig);
    CHECK(followerMode(LaneMode::freeRun, LaneMode::oneShot) == LaneMode::freeRetrig);
    CHECK(followerMode(LaneMode::freeRetrig, LaneMode::sync) == LaneMode::freeRetrig);

    // A Sync follower of a Retrig leader runs on the note clock, so the pair stays phase-locked.
    lanes[0] = {true, 5, 0.0, 1.0, 0, 0, 3, LaneMode::retrig, 0.5}; // 1/4 note
    lanes[1] = {true, 0, 0.0, 1.0, 0, 1, 4, LaneMode::sync, 0.5};   // follows lane 1 at x2
    const LaneClock clock{13.7, 0.3, 2.0, 0.1};
    CHECK(resolveLanePhase(lanes, 0, clock) == Approx(0.3));
    CHECK(resolveLanePhase(lanes, 1, clock) == Approx(0.6));
}

TEST_CASE("an empty response map sends its source straight through", "[dsp][map]") {
    const MapCurve empty;
    for (double s : {0.0, 0.25, 0.8, 1.0})
        CHECK(mapSource(empty, s, false) == s);
    for (double s : {-1.0, -0.3, 0.0, 0.6, 1.0})
        CHECK(mapSource(empty, s, true) == s);
}

TEST_CASE("a straight map is the identity for either polarity", "[dsp][map]") {
    const MapCurve uni = straightMap(false), bi = straightMap(true);
    for (double s : {0.0, 0.1, 0.5, 0.9, 1.0})
        CHECK(mapSource(uni, s, false) == Approx(s).margin(1e-6));
    for (double s : {-1.0, -0.5, 0.0, 0.5, 1.0})
        CHECK(mapSource(bi, s, true) == Approx(s).margin(1e-6));
}

TEST_CASE("a response map holds its ends and shapes its segments", "[dsp][map]") {
    // Nothing until halfway, then up to full: a macro's second half.
    const MapCurve late = maps::make({{0.5f, 0.0f}, {1.0f, 1.0f}});
    CHECK(evaluateMap(late, 0.0f) == 0.0f);
    CHECK(evaluateMap(late, 0.5f) == 0.0f);
    CHECK(evaluateMap(late, 0.75f) == Approx(0.5f));
    CHECK(evaluateMap(late, 1.0f) == 1.0f);
    // Before the first point and after the last, the map holds.
    const MapCurve band = maps::make({{0.2f, 0.3f}, {0.6f, -0.4f}});
    CHECK(evaluateMap(band, 0.0f) == Approx(0.3f));
    CHECK(evaluateMap(band, 1.0f) == Approx(-0.4f));
    // Tension bends a segment without moving its ends, and stays monotonic.
    const MapCurve bent = maps::make({{0.0f, 0.0f, 0.8f}, {1.0f, 1.0f}});
    CHECK(evaluateMap(bent, 0.5f) < 0.2f);
    float previous = -1.0f;
    for (int i = 0; i <= 100; ++i) {
        const float y = evaluateMap(bent, static_cast<float>(i) / 100.0f);
        CHECK(y >= previous);
        previous = y;
    }
    // A hold segment is a step.
    const MapCurve step = maps::make({{0.0f, 0.0f, 0.0f, Segment::hold}, {0.5f, 1.0f, 0.0f, Segment::hold}});
    CHECK(evaluateMap(step, 0.49f) == 0.0f);
    CHECK(evaluateMap(step, 0.51f) == 1.0f);
}

TEST_CASE("a baked map table plays exactly what the editor draws", "[dsp][map]") {
    using maps::make;
    struct Case {
        const char* name;
        MapCurve map;
    };
    MapCurve staircase;
    for (int i = 0; i < 16; ++i)
        addMapPoint(staircase, {static_cast<float>(i) / 16.0f, i % 2 ? 1.0f : -1.0f, 0.0f, Segment::hold});
    MapCurve zigzag;
    for (int i = 0; i < 16; ++i) {
        const float x = 0.03f + 0.06f * static_cast<float>(i) + 0.004f * static_cast<float>(i % 3);
        addMapPoint(zigzag, {x, i % 2 ? 1.0f : -1.0f, (i % 5 - 2) * 0.5f, Segment::line});
    }
    const std::array<Case, 10> cases{{
        {"straight", make({{0.0f, -1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}})},
        {"tension +1", make({{0.0f, -1.0f, 1.0f}, {1.0f, 1.0f, 0.0f}})},
        {"tension -1", make({{0.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 0.0f}})},
        {"tension +1 on 2%", make({{0.49f, -1.0f, 1.0f}, {0.51f, 1.0f, 0.0f}})},
        {"hold step at 0.3", make({{0.0f, -1.0f, 0.0f, Segment::hold}, {0.3f, 1.0f, 0.0f}})},
        {"hold step on a step edge", make({{0.0f, -1.0f, 0.0f, Segment::hold}, {0.25f, 1.0f, 0.0f}})},
        {"smooth 3%", make({{0.5f, -1.0f, 0.0f, Segment::smooth}, {0.53f, 1.0f, 0.0f}})},
        {"16-step staircase", staircase},
        {"16-point zigzag", zigzag},
        {"knee and smooth", make({{0.0f, -0.2f, -0.5f}, {0.4f, 0.9f, 0.3f, Segment::smooth}, {1.0f, 0.1f}})},
    }};
    for (const auto& c : cases) {
        for (bool bipolar : {false, true}) {
            CAPTURE(c.name, bipolar);
            MapTable route;
            route.build(c.map, bipolar);
            const auto source = [bipolar](double x01) { return bipolar ? 2.0 * x01 - 1.0 : x01; };
            // At each breakpoint and just either side of it (well inside one of the table's 256 steps): exact.
            for (int p = 0; p < c.map.count; ++p) {
                const double x = static_cast<double>(c.map.points[static_cast<std::size_t>(p)].x);
                for (double dx : {-1.0e-3, -1.0e-5, 0.0, 1.0e-5, 1.0e-3}) {
                    const double src = source(std::clamp(x + dx, 0.0, 1.0));
                    CHECK(route(src) == mapSource(c.map, src, bipolar));
                }
            }
            // Everywhere else within kTolerance's neighbourhood of the drawn map.
            double worst = 0.0;
            constexpr int kProbes = 200000;
            for (int i = 0; i <= kProbes; ++i) {
                const double src = source(static_cast<double>(i) / kProbes);
                worst = std::max(worst, std::abs(route(src) - mapSource(c.map, src, bipolar)));
            }
            CHECK(worst < 1.0e-3);
        }
    }
    // An empty map is the source itself.
    MapTable straight;
    straight.build({}, true);
    CHECK(straight(-0.37) == -0.37);
}

TEST_CASE("a one-shot plays its curve once and holds its ends", "[dsp][curve]") {
    // A decay drawn from 1 at the start to 0 near the end: periodic evaluation wraps back up to 1 after the
    // last point, the one-shot holds 0.
    const Curve decay = curves::make({{0.0f, 1.0f, -0.5f}, {0.9f, 0.0f}});
    CHECK(evaluateOneShot(decay, 0.0) == 1.0f);
    CHECK(evaluateOneShot(decay, 0.95) == 0.0f);
    CHECK(evaluateOneShot(decay, 0.999999) == 0.0f);
    CHECK(evaluate(decay, 0.95) > 0.4f);
    for (double phase = 0.0; phase < 0.9; phase += 0.01)
        CHECK(evaluateOneShot(decay, phase) == evaluate(decay, phase));
    const Curve late = curves::make({{0.2f, 0.5f}, {0.6f, -0.25f}});
    CHECK(evaluateOneShot(late, 0.1) == 0.5f);
    CHECK(evaluateOneShot(late, 0.8) == -0.25f);
    CHECK(evaluateOneShot(Curve{}, 0.5) == 0.0f);
}
