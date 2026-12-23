// SPDX-License-Identifier: GPL-3.0-or-later
// The shared motion timing (lengths, feel, speed, swing) and the shape edits: what the engines play and the
// editors draw both come from these functions, so they are held to exact answers here.
#include <hba/core/motion.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/curve_ops.h>
#include <hba/dsp/lane_math.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>

using namespace hba::dsp;
using Catch::Approx;

namespace {

// A small deterministic generator for sweeping configurations.
struct Rand {
    std::uint32_t s = 0x1234567u;
    std::uint32_t next() { return s = laneHash(s + 0x9e3779b9u); }
    double unit() { return static_cast<double>(next()) / 4294967296.0; }
    int below(int n) { return static_cast<int>(next() % static_cast<std::uint32_t>(n)); }
};

template <std::size_t N> std::array<LaneConfig, N> randomLanes(Rand& r, bool musical) {
    std::array<LaneConfig, N> lanes{};
    for (auto& cfg : lanes) {
        cfg.on = true;
        cfg.rates = kLaneLengthQuarters;
        cfg.rateIndex = r.below(static_cast<int>(kLaneLengthQuarters.size()));
        cfg.phaseDeg = r.unit() * 360.0;
        cfg.mode = static_cast<LaneMode>(r.below(5));
        cfg.follow = r.below(static_cast<int>(N) + 1);
        cfg.ratioIndex = r.below(static_cast<int>(kLaneRatios.size()));
        cfg.hz = 0.05 + r.unit() * 10.0;
        cfg.sustain = r.below(2) == 0 ? 1.0 : r.unit();
        cfg.loop = r.below(2) == 0;
        if (musical) {
            cfg.feel = r.below(3);
            cfg.speed = 0.2 + r.unit() * 4.2; // anywhere, including between the steps
            cfg.swing = r.below(3) == 0 ? 0.5 : 0.5 + r.unit() * 0.25;
        }
    }
    return lanes;
}

LaneClock randomClock(Rand& r) {
    LaneClock c;
    c.hostPpq = r.unit() * 400.0 - 8.0;
    c.notePpq = r.unit() * 40.0;
    c.freeSec = r.unit() * 600.0;
    c.noteSec = r.unit() * 20.0;
    c.releasePpq = r.below(2) == 0 ? -1.0 : c.notePpq * r.unit();
    c.seed = r.next();
    return c;
}

} // namespace

TEST_CASE("Motion timing left at its defaults plays exactly as the lanes always have", "[dsp][motion]") {
    Rand r;
    for (int trial = 0; trial < 4000; ++trial) {
        auto lanes = randomLanes<4>(r, false);
        for (auto& cfg : lanes)
            cfg.rates = kLaneRateQuarters; // the list every other product plays
        const LaneClock clock = randomClock(r);
        for (int l = 0; l < 4; ++l) {
            const int source = resolveLaneSource(lanes, l);
            const auto& leader = lanes[static_cast<std::size_t>(source)];
            const double straight = kLaneRateQuarters[static_cast<std::size_t>(leader.rateIndex)];
            const double expected =
                source == l
                    ? straight
                    : straight / kLaneRatios[static_cast<std::size_t>(lanes[static_cast<std::size_t>(l)].ratioIndex)];
            // Bit for bit: no rounding was added on the way.
            CHECK(resolveLaneLengthQuarters(lanes, l) == expected);
            const LaneMode mode = resolveLaneMode(lanes, l);
            const double deg = lanes[static_cast<std::size_t>(l)].phaseDeg;
            if (mode == LaneMode::sync)
                CHECK(resolveLanePhase(lanes, l, clock) == lanePhase(clock.hostPpq, expected, deg));
            if (mode == LaneMode::retrig)
                CHECK(resolveLanePhase(lanes, l, clock) == lanePhase(std::max(0.0, clock.notePpq), expected, deg));
            // The free rate: the leader's Hz, clamped, times the follower's ratio.
            const double hz = std::clamp(leader.hz, static_cast<double>(kLaneFloorHz), static_cast<double>(kLaneMaxHz));
            const double expectedHz =
                source == l ? hz
                            : hz * kLaneRatios[static_cast<std::size_t>(lanes[static_cast<std::size_t>(l)].ratioIndex)];
            CHECK(resolveLaneRateHz(lanes, l) == expectedHz);
            if (mode == LaneMode::freeRun)
                CHECK(resolveLanePhase(lanes, l, clock) == lanePhaseHz(clock.freeSec, expectedHz, deg));
        }
    }
}

TEST_CASE("Feel and speed set a cycle's length in exact musical steps", "[dsp][motion]") {
    std::array<LaneConfig, 1> lane{};
    lane[0].rates = kLaneLengthQuarters;
    lane[0].rateIndex = 5; // 1 bar
    CHECK(resolveLaneLengthQuarters(lane, 0) == 4.0);
    lane[0].feel = static_cast<int>(LaneFeel::dotted);
    CHECK(resolveLaneLengthQuarters(lane, 0) == 6.0);
    lane[0].feel = static_cast<int>(LaneFeel::triplet);
    CHECK(resolveLaneLengthQuarters(lane, 0) == Approx(8.0 / 3.0).epsilon(1e-15));
    lane[0].feel = 0;
    lane[0].speed = 2.0;
    CHECK(resolveLaneLengthQuarters(lane, 0) == 2.0);
    lane[0].speed = 0.25;
    CHECK(resolveLaneLengthQuarters(lane, 0) == 16.0);
    lane[0].mode = LaneMode::freeRun;
    lane[0].hz = 1.0;
    lane[0].speed = 3.0;
    CHECK(resolveLaneRateHz(lane, 0) == 3.0);

    // Between two steps the nearer by ratio plays: the boundary between x1 and x1.5 is sqrt(1.5).
    CHECK(laneSpeedStep(1.0) == 1.0);
    CHECK(laneSpeedStep(std::sqrt(1.5) * 0.999) == 1.0);
    CHECK(laneSpeedStep(std::sqrt(1.5) * 1.001) == 1.5);
    CHECK(laneSpeedStep(0.26) == 0.25);
    CHECK(laneSpeedStep(9.0) == 4.0);
    CHECK(laneSpeedStep(0.0) == 1.0);
    CHECK(laneSpeedStep(std::nan("")) == 1.0);
    for (std::size_t i = 0; i < kLaneSpeeds.size(); ++i)
        CHECK(laneSpeedIndex(kLaneSpeeds[i]) == static_cast<int>(i));

    CHECK(laneSpeedLabel(2.0) == "×2");
    CHECK(laneSpeedLabel(0.5) == "÷2");
    CHECK(parseLaneSpeed("x2") == 2.0);
    CHECK(parseLaneSpeed("×1.5") == 1.5);
    CHECK(parseLaneSpeed("÷4") == 0.25);
    CHECK(parseLaneSpeed("/3") == Approx(1.0 / 3.0));
    CHECK(parseLaneSpeed("1/2") == 0.5);
    CHECK(parseLaneSpeed("half") == 0.5);
    CHECK(parseLaneSpeed("Double") == 2.0);
    CHECK(parseLaneSpeed("0.7") == Approx(2.0 / 3.0)); // the step it plays
    CHECK_FALSE(parseLaneSpeed("fast").has_value());
    CHECK_FALSE(parseLaneSpeed("").has_value());
    // Every label reads back as its own step.
    for (std::size_t i = 0; i < kLaneSpeeds.size(); ++i)
        CHECK(parseLaneSpeed(kLaneSpeedLabels[i]) == kLaneSpeeds[i]);
}

TEST_CASE("Every speed lands back on the grid: at every twelfth bar all of them are at their start", "[dsp][motion]") {
    std::array<LaneConfig, 1> lane{};
    lane[0].rates = kLaneLengthQuarters;
    lane[0].rateIndex = 5; // 1 bar
    lane[0].phaseDeg = 90.0;
    for (double speed : kLaneSpeeds) {
        lane[0].speed = speed;
        for (int k = 0; k < 6; ++k) {
            LaneClock clock;
            clock.hostPpq = 48.0 * static_cast<double>(k);
            CHECK(resolveLanePhase(lane, 0, clock) == Approx(0.25).margin(1e-9));
        }
    }
}

TEST_CASE("Swing delays the second sixteenth of every pair and leaves the eighths in place", "[dsp][motion]") {
    for (double w : {0.5, 0.55, 2.0 / 3.0, 0.75}) {
        for (int k = -4; k < 40; ++k) {
            const double eighth = 0.5 * static_cast<double>(k);
            CHECK(laneSwingWarp(eighth, w) == Approx(eighth).margin(1e-12));
            // The second sixteenth of the pair is reached `w` of the way through it.
            CHECK(laneSwingWarp(eighth + 0.5 * w, w) == Approx(eighth + 0.25).margin(1e-12));
        }
        double last = laneSwingWarp(-3.0, w);
        for (int i = 1; i < 2000; ++i) {
            const double q = -3.0 + 0.0137 * static_cast<double>(i);
            const double warped = laneSwingWarp(q, w);
            CHECK(warped > last); // always moving forward
            CHECK(laneSwingUnwarp(warped, w) == Approx(q).margin(1e-9));
            last = warped;
        }
    }
    // Straight is the clock itself, bit for bit.
    CHECK(laneSwingWarp(123.456789, 0.5) == 123.456789);
}

TEST_CASE("A lane's resolved time plays exactly what the lane plays", "[dsp][motion]") {
    Rand r;
    for (int trial = 0; trial < 3000; ++trial) {
        const auto lanes = randomLanes<6>(r, true);
        const LaneClock clock = randomClock(r);
        for (int l = 0; l < 6; ++l) {
            const LaneTime t = resolveLaneTime(lanes, l);
            CHECK(laneTimePhase(t, clock) == resolveLanePhase(lanes, l, clock));
            if (t.tempo() && t.mode != LaneMode::oneShot) {
                const double q = t.mode == LaneMode::retrig ? std::max(0.0, clock.notePpq) : clock.hostPpq;
                LaneClock only;
                only.hostPpq = q;
                only.notePpq = q;
                CHECK(laneTimePhaseAt(t, q) == laneTimePhase(t, only));
            }
        }
    }
}

TEST_CASE("The shared shape formula is the one the lanes evaluate", "[dsp][motion]") {
    Rand r;
    std::array<Curve, 2> curves{curve_ops::randomise(7, 16, 2), curves::sine()};
    for (int trial = 0; trial < 500; ++trial) {
        auto lanes = randomLanes<2>(r, true);
        for (auto& cfg : lanes) {
            cfg.follow = 0;
            cfg.shape = r.below(9);
        }
        const LaneClock clock = randomClock(r);
        for (int l = 0; l < 2; ++l) {
            const auto shape = static_cast<LaneWaveform>(lanes[static_cast<std::size_t>(l)].shape);
            const bool perNote = laneModeRetriggers(resolveLaneMode(lanes, l));
            const double position = resolveLanePosition(lanes, l, clock);
            CHECK(laneShapeValue(shape, curves[static_cast<std::size_t>(l)], position, l, perNote ? clock.seed : 0U) ==
                  Approx(evaluateLaneOutput(lanes, curves, l, clock)).margin(1e-9));
        }
    }
}

namespace {
// A shape sampled away from its points' exact positions (where a hold's jump makes the side ambiguous).
template <class F> void sampled(F&& check) {
    for (int i = 0; i < 997; ++i)
        check((static_cast<double>(i) + 0.5) / 997.0);
}
Curve gatesAndGlides() {
    return curves::make({{0.0f, 1.0f, 0.0f, Segment::hold},
                         {0.125f, -1.0f, 0.0f, Segment::hold},
                         {0.25f, 0.5f, 0.0f, Segment::smooth},
                         {0.5f, -0.5f, 0.0f, Segment::line},
                         {0.75f, 0.9f, 0.0f, Segment::hold},
                         {0.875f, -0.3f, 0.0f, Segment::smooth}});
}
} // namespace

TEST_CASE("A Motion line fits exactly when its final endpoints fit", "[dsp][motion]") {
    Curve original = curve_ops::randomise(42, 32, 0);
    REQUIRE(curve_ops::repeat(original, 2));
    REQUIRE(original.count == kMaxCurvePoints);
    constexpr float start = 16.f / 64.f;
    constexpr float end = 17.f / 64.f;
    for (bool backwards : {false, true}) {
        CAPTURE(backwards);
        Curve c = original;
        const bool accepted = backwards ? curve_ops::drawLine(c, end, 0.5f, start, -0.5f)
                                        : curve_ops::drawLine(c, start, -0.5f, end, 0.5f);
        CHECK(accepted);
        CHECK(c.count == kMaxCurvePoints);
        CHECK(evaluate(c, start) == -0.5f);
        CHECK(evaluate(c, (start + end) / 2) == 0.f);
        CHECK(evaluate(c, end) == 0.5f);
        CHECK(evaluate(c, 17.5 / 64.) == 0.5f);
        CHECK(evaluate(c, 18. / 64.) == evaluate(original, 18. / 64.));
    }
    Curve c = original;
    CHECK_FALSE(curve_ops::drawLine(c, start, -0.5f, 16.5f / 64.f, 0.5f));
    CHECK(c == original);
    REQUIRE(curve_ops::drawLine(c, start, -0.5f, 18.f / 64.f, 0.5f));
    CHECK(c.count == kMaxCurvePoints - 1);
}

TEST_CASE("Shape edits do exactly what they say", "[dsp][motion][curve]") {
    const Curve c = gatesAndGlides();

    SECTION("invert") {
        const Curve inv = curve_ops::invert(c);
        sampled([&](double x) { CHECK(evaluate(inv, x) == Approx(-evaluate(c, x)).margin(1e-6)); });
        CHECK(curve_ops::invert(inv) == c);
    }
    SECTION("reverse plays it backwards") {
        Curve rev = c;
        REQUIRE(curve_ops::reverse(rev));
        sampled([&](double x) { CHECK(evaluate(rev, x) == Approx(evaluate(c, 1.0 - x)).margin(1e-4)); });
        // Twice is the shape again (the hair-wide points aside).
        Curve again = rev;
        REQUIRE(curve_ops::reverse(again));
        sampled([&](double x) { CHECK(evaluate(again, x) == Approx(evaluate(c, x)).margin(1e-4)); });
    }
    SECTION("repeat") {
        Curve twice = c;
        REQUIRE(curve_ops::repeat(twice, 2));
        sampled([&](double x) {
            const double y = 2.0 * x;
            CHECK(evaluate(twice, x) == Approx(evaluate(c, y - std::floor(y))).margin(1e-4));
        });
        Curve full = c;
        CHECK_FALSE(curve_ops::repeat(full, 11)); // 66 points: too many
        CHECK(full == c);
    }
    SECTION("mirror") {
        Curve m = c;
        REQUIRE(curve_ops::mirror(m));
        sampled([&](double x) {
            const double expected = x < 0.5 ? evaluate(c, 2.0 * x) : evaluate(c, 2.0 * (1.0 - x));
            CHECK(evaluate(m, x) == Approx(expected).margin(1e-4));
        });
    }
    SECTION("shift") {
        const Curve s = curve_ops::shift(c, 0.25f);
        sampled([&](double x) {
            const double y = x - 0.25;
            CHECK(evaluate(s, x) == Approx(evaluate(c, y - std::floor(y))).margin(1e-4));
        });
    }
    SECTION("the pencil holds one cell and keeps every point outside it") {
        Curve p = c;
        REQUIRE(curve_ops::paintStep(p, 0.5f, 0.5625f, 0.75f));
        // The segment before the cell now arrives at the painted value; after it the shape carries on.
        sampled([&](double x) {
            if (x > 0.5 && x < 0.5625)
                CHECK(evaluate(p, x) == Approx(0.75));
            else if (x < 0.25 || x > 0.5626)
                CHECK(evaluate(p, x) == Approx(evaluate(c, x)).margin(1e-4));
        });
        // A cell on a run of holds changes nothing else at all.
        Curve g = curve_ops::euclid(5, 16, 0, 0.5f);
        const Curve before = g;
        REQUIRE(curve_ops::paintStep(g, 4.0f / 16.0f, 5.0f / 16.0f, 0.25f));
        sampled([&](double x) {
            if (x > 4.0 / 16.0 && x < 5.0 / 16.0)
                CHECK(evaluate(g, x) == Approx(0.25));
            else
                CHECK(evaluate(g, x) == evaluate(before, x));
        });
    }
    SECTION("the line replaces what was between its ends") {
        Curve l = c;
        REQUIRE(curve_ops::drawLine(l, 0.3f, -1.0f, 0.6f, 1.0f));
        sampled([&](double x) {
            if (x > 0.3 && x < 0.6)
                CHECK(evaluate(l, x) == Approx(-1.0 + 2.0 * (x - 0.3) / 0.3).margin(1e-4));
            else if (x < 0.25 || x > 0.75)
                CHECK(evaluate(l, x) == Approx(evaluate(c, x)).margin(1e-4));
        });
    }
    SECTION("edits that reach the end of the cycle keep its start") {
        // No point at 0: the last point's segment plays over the cycle's start, and still does after the last
        // cell is painted (exactly, where that segment is straight).
        const Curve zigzag = curves::make({{0.25f, 1.0f}, {0.75f, -1.0f}});
        Curve p = zigzag;
        REQUIRE(curve_ops::paintStep(p, 15.0f / 16.0f, 1.0f, 0.5f));
        sampled([&](double x) {
            if (x > 15.0 / 16.0)
                CHECK(evaluate(p, x) == Approx(0.5));
            else if (x < 0.74)
                CHECK(evaluate(p, x) == Approx(evaluate(zigzag, x)).margin(1e-4));
        });
        // A glide split at the start is close, not exact.
        const Curve sine = curves::sine();
        Curve q = sine;
        REQUIRE(curve_ops::paintStep(q, 15.0f / 16.0f, 1.0f, 0.5f));
        CHECK(evaluate(q, 0.0) == Approx(evaluate(sine, 0.0)).margin(1e-4));
        sampled([&](double x) {
            if (x < 0.25)
                CHECK(evaluate(q, x) == Approx(evaluate(sine, x)).margin(0.25));
        });
        // A line to the right edge ends there at its own height.
        Curve tri = curves::triangle();
        REQUIRE(curve_ops::drawLine(tri, 0.5f, -1.0f, 1.0f, 1.0f));
        CHECK(evaluate(tri, 0.99) == Approx(0.96).margin(1e-3));
        CHECK(evaluate(tri, 0.75) == Approx(0.0).margin(1e-3));
        CHECK(evaluate(tri, 0.1) == Approx(evaluate(curves::triangle(), 0.1)).margin(1e-4));
        // A line across the whole cycle is that ramp.
        Curve ramp = curves::sine();
        REQUIRE(curve_ops::drawLine(ramp, 0.0f, -1.0f, 1.0f, 1.0f));
        sampled([&](double x) { CHECK(evaluate(ramp, x) == Approx(-1.0 + 2.0 * x / 0.9999).margin(1e-3)); });
    }
    SECTION("Euclidean rhythms") {
        const char* tresillo = "x..x..x.";
        for (int k = 0; k < 8; ++k)
            CHECK(curve_ops::euclidHit(3, 8, k) == (tresillo[k] == 'x'));
        const Curve e = curve_ops::euclid(3, 8, 0, 0.5f);
        CHECK(evaluate(e, 0.5 / 16.0) == 1.0f);  // the first hit, open
        CHECK(evaluate(e, 1.5 / 16.0) == -1.0f); // closed for the rest of its step
        CHECK(evaluate(e, 6.5 / 16.0) == 1.0f);  // the second hit, on step 3
        CHECK(evaluate(e, 2.5 / 16.0) == -1.0f);
    }
    SECTION("randomise is the same for the same seed") {
        CHECK(curve_ops::randomise(42, 16, 2) == curve_ops::randomise(42, 16, 2));
        CHECK_FALSE(curve_ops::randomise(42, 16, 2) == curve_ops::randomise(43, 16, 2));
        CHECK(curve_ops::randomise(1, 64, 0).count == 64);
    }
}

namespace lane_layout {
// A product's modulator parameters, as laneConfigs reads them: fifteen per lane, found through modParam.
enum class Field { on, rate, phase, depth, shape, follow, ratio, mode, hz, sustain, loop, feel, speed, swing, count };
constexpr int kLanes = 2;
constexpr int kFields = static_cast<int>(Field::count);
constexpr int modParam(int lane, Field field) { return lane * kFields + static_cast<int>(field); }
constexpr auto kValues = static_cast<std::size_t>(kLanes * kFields);

struct Params {
    std::array<float, kValues> values{};
    float& set(int lane, Field field) { return values[static_cast<std::size_t>(modParam(lane, field))]; }
    float operator[](int id) const { return values[static_cast<std::size_t>(id)]; }
    bool on(int id) const { return (*this)[id] >= 0.5f; }
    int choice(int id) const { return static_cast<int>((*this)[id] + 0.5f); }
};
} // namespace lane_layout

TEST_CASE("laneConfigs reads every lane field from a product's parameters", "[dsp][lane]") {
    using lane_layout::Field;
    lane_layout::Params params;
    params.set(1, Field::on) = 1.0f;
    params.set(1, Field::rate) = 3.0f;
    params.set(1, Field::phase) = 90.0f;
    params.set(1, Field::depth) = 0.5f;
    params.set(1, Field::shape) = 99.0f; // past the last shape: held to Envelope
    params.set(1, Field::follow) = 1.0f;
    params.set(1, Field::ratio) = 4.0f;
    params.set(1, Field::mode) = 99.0f; // past the last mode: held to Free Retrig
    params.set(1, Field::hz) = 2.5f;
    params.set(1, Field::sustain) = 0.25f;
    params.set(1, Field::loop) = 1.0f;
    params.set(1, Field::feel) = 7.0f; // past the last feel: held to Triplet
    params.set(1, Field::speed) = 2.0f;
    params.set(1, Field::swing) = 0.625f;
    static constexpr std::array<double, 3> kRates{4.0, 2.0, 1.0};

    const auto lanes = laneConfigs<lane_layout::kLanes, Field>(params, kRates);

    const LaneConfig& rest = lanes[0];
    CHECK_FALSE(rest.on);
    CHECK(rest.rateIndex == 0);
    CHECK(rest.shape == 0);
    CHECK(rest.mode == LaneMode::sync);
    CHECK(rest.feel == 0);
    CHECK_FALSE(rest.loop);

    const LaneConfig& set = lanes[1];
    CHECK(set.on);
    CHECK(set.rateIndex == 3);
    CHECK(set.phaseDeg == 90.0);
    CHECK(set.depth == 0.5);
    CHECK(set.shape == static_cast<int>(LaneWaveform::adsr));
    CHECK(set.follow == 1);
    CHECK(set.ratioIndex == 4);
    CHECK(set.mode == LaneMode::freeRetrig);
    CHECK(set.hz == 2.5);
    CHECK(set.sustain == 0.25);
    CHECK(set.loop);
    CHECK(set.feel == static_cast<int>(kLaneFeelFactors.size()) - 1);
    CHECK(set.speed == 2.0);
    CHECK(set.swing == 0.625);
    for (const auto& lane : lanes) {
        CHECK(lane.rates.data() == kRates.data());
        CHECK(lane.rates.size() == kRates.size());
    }
}

TEST_CASE("drawLine spanning all existing points leaves no stray carry point past x1", "[dsp][motion]") {
    Curve c = curves::square();
    REQUIRE(curve_ops::drawLine(c, 0.0f, -0.5f, 0.8f, 0.5f));
    CHECK(c.count == 2);
    CHECK(evaluate(c, 0.0f) == Approx(-0.5f).margin(1e-5f));
    CHECK(evaluate(c, 0.8f) == Approx(0.5f).margin(1e-5f));
    CHECK(evaluate(c, 0.8002f) == Approx(0.5f).margin(0.01f));
}

namespace compact_lane {
// A lane layout without follow/ratio and reading switches through flag() instead of on(), plus unscaled motion.
enum class Kind : std::uint8_t { continuous, toggle, choice };
enum class Unit : std::uint8_t { none, degrees, hz };
enum class Field : std::uint8_t { on, rate, phase, depth, shape, mode, hz, sustain, loop, feel, swing, speed, count };
constexpr int kLanes = 2;
constexpr int kFields = static_cast<int>(Field::count);
enum class ParamId : std::uint8_t { count = static_cast<std::uint8_t>(kLanes * kFields) };
constexpr ParamId modParam(int lane, Field field) noexcept {
    return static_cast<ParamId>(lane * kFields + static_cast<int>(field));
}
enum class Source : std::uint8_t { off, mod1, mod2, macro1, count };
struct SourceInfo {
    std::string_view name;
    bool bipolar = false;
};
constexpr std::array<SourceInfo, 4> kSources{{{"Off", false}, {"Mod 1", true}, {"Mod 2", true}, {"Macro 1", false}}};
struct Spec {
    Kind kind = Kind::continuous;
    float min = 0.0f, max = 1.0f, skew = 1.0f;
    Unit unit = Unit::none;
    hba::core::ModScale mod = hba::core::ModScale::none;
    float modReach = 0.0f;
};
constexpr std::array<Spec, static_cast<std::size_t>(ParamId::count)> kSpecs = [] {
    std::array<Spec, static_cast<std::size_t>(ParamId::count)> t{};
    for (int l = 0; l < kLanes; ++l) {
        t[static_cast<std::size_t>(modParam(l, Field::phase))] = {
            Kind::continuous, 0.0f, 360.0f, 1.0f, Unit::degrees, hba::core::ModScale::wrap, 360.0f};
        t[static_cast<std::size_t>(modParam(l, Field::depth))] = {
            Kind::continuous, 0.0f, 1.0f, 1.0f, Unit::none, hba::core::ModScale::linear, 1.0f};
        t[static_cast<std::size_t>(modParam(l, Field::hz))] = {
            Kind::continuous, 0.05f, 20.0f, 0.0f, Unit::hz, hba::core::ModScale::octaves, 2.0f};
        t[static_cast<std::size_t>(modParam(l, Field::sustain))] = {
            Kind::continuous, 0.0f, 1.0f, 1.0f, Unit::none, hba::core::ModScale::linear, 1.0f};
        t[static_cast<std::size_t>(modParam(l, Field::speed))] = {
            Kind::continuous, 0.25f, 4.0f, 0.0f, Unit::none, hba::core::ModScale::octaves, 2.0f};
        t[static_cast<std::size_t>(modParam(l, Field::swing))] = {
            Kind::continuous, 0.5f, 0.75f, 1.0f, Unit::none, hba::core::ModScale::linear, 0.25f};
    }
    return t;
}();

using Matrix = hba::core::ModMatrix<ParamId, Source, kSpecs, kSources, 4>;

struct Params {
    std::array<float, static_cast<std::size_t>(ParamId::count)> values{};
    float& operator[](ParamId id) noexcept { return values[static_cast<std::size_t>(id)]; }
    float operator[](ParamId id) const noexcept { return values[static_cast<std::size_t>(id)]; }
    bool flag(ParamId id) const noexcept { return (*this)[id] >= 0.5f; }
    int choice(ParamId id) const noexcept { return static_cast<int>((*this)[id] + 0.5f); }
};

struct Motion {
    using Matrix = compact_lane::Matrix;
    static constexpr int count = kLanes;
    static constexpr auto& rates = hba::dsp::kLaneLengthQuarters;
    using Field = compact_lane::Field;
    static constexpr Source source(int mod) noexcept { return static_cast<Source>(1 + mod); }
};
} // namespace compact_lane

TEST_CASE("motion.h supports flag() params, lanes without follow/ratio, and unscaled runModulators", "[dsp][motion]") {
    using namespace compact_lane;
    Params params;
    params[modParam(0, Field::on)] = 1.0f;
    params[modParam(0, Field::rate)] = 5.0f; // 1 bar
    params[modParam(0, Field::depth)] = 0.25f;
    params[modParam(0, Field::shape)] = static_cast<float>(LaneWaveform::square);
    params[modParam(0, Field::speed)] = 1.0f;
    params[modParam(0, Field::swing)] = 0.5f;

    const auto base = hba::core::modConfigs<Motion>(params);
    CHECK(base[0].on);
    CHECK(base[0].follow == 0);
    CHECK(base[0].ratioIndex == 3);
    CHECK_FALSE(base[1].on);

    Matrix::Routes routes{};
    routes[0] = Matrix::route(Source::macro1, modParam(0, Field::depth), 0.5f);
    Matrix::SourceValues sources{};
    sources[static_cast<std::size_t>(Source::macro1)] = 1.0;

    const auto liveOnly = hba::core::liveModConfigs<Motion>(params, routes, sources);
    CHECK(liveOnly[0].depth == Approx(0.75));
    CHECK(sources[static_cast<std::size_t>(Source::mod1)] == 0.0);

    const hba::core::ModCurves<Motion> curves{curves::sine(), curves::sine()};
    LaneClock clock;
    clock.hostPpq = 0.5;
    const auto played = hba::core::runModulators<Motion>(params, routes, curves, clock, sources);
    CHECK(played[0].depth == Approx(0.75));
    CHECK(sources[static_cast<std::size_t>(Source::mod1)] == Approx(0.75));
    CHECK(sources[static_cast<std::size_t>(Source::mod2)] == 0.0);
}

TEST_CASE("One-shot Motion wraps the start offset but holds the end after elapsed time", "[dsp][motion]") {
    std::array<LaneConfig, 2> lanes{};
    lanes[0].mode = LaneMode::oneShot;
    lanes[0].rateIndex = 3;
    lanes[0].phaseDeg = 390.;
    lanes[1].follow = 1;
    lanes[1].phaseDeg = -90.;
    LaneClock clock;
    CHECK(resolveLanePhase(lanes, 0, clock) == Approx(1. / 12.));
    CHECK(resolveLanePhase(lanes, 1, clock) == Approx(0.75));
    CHECK(laneTimePhase(resolveLaneTime(lanes, 1), clock) == Approx(0.75));
    lanes[0].phaseDeg = 360.;
    CHECK(resolveLanePhase(lanes, 0, clock) == 0.);
    clock.notePpq = 5.;
    CHECK(resolveLanePhase(lanes, 0, clock) == Approx(0.999999));
    lanes[1].sustain = 0.5;
    clock.notePpq = 0.;
    CHECK(resolveLanePhase(lanes, 1, clock) == 0.5);
    lanes[1].loop = true;
    CHECK(resolveLanePhase(lanes, 1, clock) == 0.25);
    clock.releasePpq = 0.5;
    clock.notePpq = 1.5;
    CHECK(resolveLanePhase(lanes, 1, clock) == 0.75);
}

TEST_CASE("Free Motion integrates the rate after host and matrix changes", "[dsp][motion][automation]") {
    using namespace compact_lane;
    Params params;
    params[modParam(0, Field::on)] = 1.0f;
    params[modParam(0, Field::mode)] = static_cast<float>(LaneMode::freeRun);
    params[modParam(0, Field::hz)] = 1.0f;
    params[modParam(0, Field::speed)] = 1.0f;
    params[modParam(0, Field::depth)] = 1.0f;
    Matrix::Routes routes{};
    routes[0] = Matrix::route(Source::macro1, modParam(0, Field::hz), 0.5f);
    Matrix::SourceValues sources{};
    const hba::core::ModCurves<Motion> curves{};
    hba::core::ModPlayback<Motion> playback{};
    LaneClock clock;
    const auto tick = [&](double seconds) {
        clock.freeSec = seconds;
        const auto live = hba::core::runModulators<Motion>(params, routes, curves, clock, sources, &playback);
        CHECK(laneTimePhase(resolveLaneTime(live, 0), clock) == resolveLanePhase(live, 0, clock));
        return resolveLanePosition(live, 0, clock);
    };
    CHECK(tick(10.25) == Approx(10.25));
    params[modParam(0, Field::hz)] = 1.05f;
    CHECK(tick(10.25) == Approx(10.25));
    CHECK(sources[static_cast<std::size_t>(Source::mod1)] == Approx(1.0));
    sources[static_cast<std::size_t>(Source::macro1)] = 1.0;
    CHECK(tick(10.35) == Approx(10.355));
    ++clock.seed;
    CHECK(tick(10.45) == Approx(10.565));
    CHECK(tick(0) == 0.0);
}

TEST_CASE("Linked Free R lanes preserve Drift cycle counts and restart together", "[dsp][motion][automation]") {
    std::array<LaneConfig, 2> lanes{};
    lanes[0].mode = LaneMode::freeRetrig;
    lanes[0].shape = static_cast<int>(LaneWaveform::drift);
    lanes[0].hz = 2.0;
    lanes[1].follow = 1;
    lanes[1].ratioIndex = 4;
    std::array<Curve, 2> curves{};
    std::array<LanePlayback, 2> playback{};
    LaneClock clock;
    clock.freeSec = 1000.0;
    clock.noteSec = 4.125;
    const auto tick = [&](double cycles) {
        for (int m : {1, 0}) {
            const double expected = cycles * (m + 1);
            const double value = playback[static_cast<std::size_t>(m)].play(lanes, curves, m, clock);
            CHECK(resolveLanePosition(lanes, m, clock) == Approx(expected));
            CHECK(value == Approx(laneDrift(expected, 0, clock.seed)));
        }
    };
    tick(8.25);
    lanes[0].speed = 2.0;
    tick(8.25);
    clock.freeSec += 0.125;
    clock.noteSec += 0.125;
    tick(8.75);
    ++clock.seed;
    clock.noteSec = 0.0;
    tick(0.0);
}

TEST_CASE("Sync length and phase edits slew the send and leave the host grid exact", "[dsp][motion][automation]") {
    std::array<LaneConfig, 1> lanes{};
    auto& cfg = lanes[0];
    cfg.on = true;
    cfg.depth = 1.0;
    cfg.rateIndex = 3;
    std::array<Curve, 1> curves{};
    LanePlayback playback;
    LaneClock clock;
    clock.hostPpq = 3;
    clock.freeSec = 10;
    const auto send = [&] { return playback.send(lanes, curves, 0, clock, 1.0); };
    CHECK(send() == Approx(-1.0));
    cfg.rateIndex = 4;
    CHECK(send() == Approx(-1.0));
    CHECK(resolveLanePhase(lanes, 0, clock) == 0.5);
    clock.freeSec += 0.0015;
    CHECK(send() == Approx(-0.5));
    clock.freeSec += 0.002;
    CHECK(send() == evaluateLaneSend(lanes, curves, 0, clock, 1.0));
    cfg.phaseDeg = 270;
    CHECK(send() == Approx(0.0).margin(1e-12));
    clock.freeSec += 0.004;
    CHECK(send() == Approx(1.0));
    clock.hostPpq = -2;
    CHECK(send() == Approx(-1.0));
    cfg.mode = LaneMode::retrig;
    ++clock.seed;
    clock.notePpq = 1;
    CHECK(send() == Approx(1.0));
}
