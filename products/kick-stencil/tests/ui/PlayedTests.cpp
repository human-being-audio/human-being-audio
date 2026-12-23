// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's pictures draw every value as it plays (ui/src/played.h): at rest, the set values through the same
// transform the engine applies at a hit. These check that transform against the engine itself: the next hit the
// pictures show is the hit the engine plays when the active slot is struck at full velocity, with the routes,
// the kit slot, its morph, Tight, Force, Zero-X and the key mode in play, and nothing applied twice.
#include "../../ui/tools/fake_model.h"
#include "played.h"

#include <hba/dsp/lane_math.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

using namespace dt;
using namespace dt::ui;
using Catch::Approx;

namespace {

std::string presetPath(const char* file) { return std::string(DT_PRESET_DIR) + "/" + file; }

// Strikes the active slot at full velocity and compares the hit the engine reports with the one drawn at rest.
void checkRestHitIsPlayed(FakeModel& model) {
    for (int i = 0; i < 12; ++i) // macros glide to where they are set; the last hit ends
        model.refreshVisuals();
    Context ctx(model);
    const Hit drawn = restHit(ctx);
    const Params rest = restParams(ctx);
    model.strike();
    model.refreshVisuals();
    const auto& t = model.visuals();
    REQUIRE(t.sounding);
    CHECK(drawn.baseHz == Approx(t.hit.baseHz).epsilon(1.0e-4));
    CHECK(drawn.startHz == Approx(t.hit.startHz).epsilon(1.0e-4));
    CHECK(drawn.lengthSec * 1000.0 == Approx(t.hit.lengthMs).epsilon(1.0e-4));
    CHECK(drawn.sweep == Approx(t.hit.sweepOctaves).epsilon(1.0e-4));
    CHECK(drawn.force == Approx(t.hit.force).epsilon(1.0e-5));
    CHECK(drawn.boxDepthDb == Approx(t.hit.boxCutDepthDb).epsilon(1.0e-4));
    CHECK(drawn.slotIndex == t.hit.slot);
    // Every destination read at the hit plays what the rest values say.
    for (const auto& info : kModDests) {
        if (info.timing != ModTiming::hit)
            continue;
        INFO(spec(info.param).key);
        CHECK(rest[info.param] == Approx(t.played[static_cast<std::size_t>(info.param)]).margin(1.0e-4));
    }
    // While it sounds, the pictures read the engine's report.
    const Hit played = playedHit(ctx);
    CHECK(played.sounding);
    CHECK(played.baseHz == Approx(t.hit.baseHz));
    CHECK(played.lengthSec * 1000.0 == Approx(t.hit.lengthMs));
}

} // namespace

TEST_CASE("The next hit the editor draws is the hit the engine plays", "[ui][played]") {
    SECTION("a factory preset as it is") {
        FakeModel model;
        REQUIRE(model.loadFile(presetPath("01-neuro-core-52.json")));
        checkRestHitIsPlayed(model);
    }
    SECTION("Tight, Zero-X, another slot and its morph") {
        FakeModel model;
        REQUIRE(model.loadFile(presetPath("09-twin-t-808-sub.json")));
        model.set(ParamId::tight, 0.6f);
        model.set(ParamId::zeroCross, 1.0f);
        model.set(ParamId::activeSlot, 3.0f);
        model.set(ParamId::slotMorph, 0.35f);
        model.set(ParamId::boxCutDb, 6.0f);
        checkRestHitIsPlayed(model);
    }
    SECTION("in Chromatic a struck slot keeps its own Tune") {
        FakeModel model;
        model.set(ParamId::keyTrack, 1.0f);
        model.set(ParamId::activeSlot, 2.0f);
        checkRestHitIsPlayed(model);
    }
    SECTION("macros and the Note source move what the hit takes, once") {
        FakeModel model;
        model.setModRoute(5, ModRoute{ModSource::macro1, *modDestFor(ParamId::tuneHz), 0.5f, {}});
        model.setModRoute(6, ModRoute{ModSource::macro2, *modDestFor(ParamId::punchAmt), -0.4f, {}});
        model.setModRoute(7, ModRoute{ModSource::note, *modDestFor(ParamId::lengthMs), 0.8f, {}});
        model.setModRoute(8, ModRoute{ModSource::env1, *modDestFor(ParamId::boxCutDb), 0.3f, {}});
        model.set(ParamId::macro1, 0.6f);
        model.set(ParamId::macro2, 0.9f);
        model.set(ParamId::activeSlot, 1.0f);
        checkRestHitIsPlayed(model);
    }
    SECTION("an LFO that restarts at the hit: Retrig sends its start") {
        // Ramp down starts at its top: half an octave on Tune 50 Hz plays 70.7 Hz.
        FakeModel model;
        model.set(ParamId::lfoMode, 1.0f);  // Retrig
        model.set(ParamId::lfoShape, 3.0f); // Ramp down
        model.set(ParamId::tuneHz, 50.0f);
        model.setModRoute(5, ModRoute{ModSource::lfo, *modDestFor(ParamId::tuneHz), 0.5f, {}});
        Context ctx(model);
        CHECK(restParams(ctx)[ParamId::tuneHz] == Approx(50.0 * std::sqrt(2.0)).epsilon(1.0e-4));
        checkRestHitIsPlayed(model);
    }
    SECTION("an LFO that restarts at the hit: Free R sends its start at its phase") {
        FakeModel model;
        model.set(ParamId::lfoMode, 3.0f);  // Free R
        model.set(ParamId::lfoShape, 0.0f); // Sine, a quarter in
        model.set(ParamId::lfoPhase, 90.0f);
        model.setModRoute(5, ModRoute{ModSource::lfo, *modDestFor(ParamId::punchAmt), -0.3f, {}});
        Context ctx(model);
        CHECK(restParams(ctx)[ParamId::punchAmt] < model.get(ParamId::punchAmt) - 0.1f); // drawn moved, as played
        checkRestHitIsPlayed(model);
    }
    SECTION("a Drift LFO starts each hit at its own level: drawn at none") {
        FakeModel model;
        model.set(ParamId::lfoMode, 1.0f);  // Retrig
        model.set(ParamId::lfoShape, 7.0f); // Drift
        model.setModRoute(5, ModRoute{ModSource::lfo, *modDestFor(ParamId::tuneHz), 0.5f, {}});
        Context ctx(model);
        CHECK(restParams(ctx)[ParamId::tuneHz] == Approx(model.get(ParamId::tuneHz)));
    }
}

TEST_CASE("While a hit sounds, the box cut is drawn as it plays now, not as it began", "[ui][played]") {
    FakeModel model;
    model.setModRoute(5, ModRoute{ModSource::env1, *modDestFor(ParamId::boxCutDb), 0.5f, {}});
    model.set(ParamId::tight, 0.4f);
    for (int i = 0; i < 12; ++i)
        model.refreshVisuals();
    model.strike();
    for (int i = 0; i < 4; ++i) // 67 ms in: Env 1 has fallen
        model.refreshVisuals();
    const auto& t = model.visuals();
    REQUIRE(t.sounding);
    Context ctx(model);
    const double now = static_cast<double>(t.played[static_cast<std::size_t>(ParamId::boxCutDb)]) +
                       2.5 * static_cast<double>(t.played[static_cast<std::size_t>(ParamId::tight)]);
    CHECK(playedHit(ctx).boxDepthDb == Approx(now).margin(1.0e-4));
    CHECK(std::abs(now - static_cast<double>(t.hit.boxCutDepthDb)) > 0.5); // it has moved since the hit began
}

TEST_CASE("A handle stores the set value that plays where it is put", "[ui][played]") {
    FakeModel model;
    model.setModRoute(5, ModRoute{ModSource::macro1, *modDestFor(ParamId::tuneHz), 0.5f, {}});
    model.setModRoute(6, ModRoute{ModSource::macro1, *modDestFor(ParamId::punchAmt), 0.3f, {}});
    model.set(ParamId::macro1, 0.8f);
    Context ctx(model);
    // A log destination moved by octaves, a linear one by its units: storing the value that plays 80 Hz (or
    // 50% Punch) and reading it back through the routes gives 80 Hz (50%).
    model.set(ParamId::tuneHz, storeFor(ctx, ParamId::tuneHz, 80.0));
    CHECK(restParams(ctx)[ParamId::tuneHz] == Approx(80.0f).epsilon(1.0e-4));
    model.set(ParamId::punchAmt, storeFor(ctx, ParamId::punchAmt, 0.5));
    CHECK(restParams(ctx)[ParamId::punchAmt] == Approx(0.5f).margin(1.0e-5));
}

TEST_CASE("The hit is drawn again when a route's second source changes", "[ui][played]") {
    FakeModel model;
    Context ctx(model);
    const float before = playedKey(ctx);
    auto route = model.modRoute(0);
    route.via = ModSource::macro2;
    model.setModRoute(0, route);
    CHECK(playedKey(ctx) != before);
}

TEST_CASE("The hit is drawn again when the bend or the snap of a curve's point changes", "[ui][played]") {
    FakeModel model;
    Context ctx(model);
    const auto redraws = [&](const auto& edit) {
        const float before = playedKey(ctx);
        edit();
        return playedKey(ctx) != before;
    };
    auto route = model.modRoute(0);
    route.map = {{{{0.0f, 0.0f}, {1.0f, 1.0f}}}, 2};
    model.setModRoute(0, route);
    CHECK(redraws([&] {
        route.map.points[0].tension += 0.01f;
        model.setModRoute(0, route);
    }));
    CHECK(redraws([&] {
        route.map.points[0].segment = hba::dsp::Segment::hold;
        model.setModRoute(0, route);
    }));
    for (int m = 0; m < kModulatorCount; ++m) {
        CAPTURE(m);
        auto curve = model.modCurve(m);
        CHECK(redraws([&] {
            curve.points[0].tension += 0.01f;
            model.setModCurve(m, curve);
        }));
        CHECK(redraws([&] {
            curve.points[0].segment = hba::dsp::Segment::hold;
            model.setModCurve(m, curve);
        }));
    }
    auto pitch = model.pitchCurve();
    CHECK(redraws([&] {
        pitch.nodes[0].seg = hba::dsp::EnvSegment::hold;
        model.setPitchCurve(pitch);
    }));
}

TEST_CASE("A route that pins a value at its range's end still inverts", "[ui][played]") {
    // Tune 100 Hz up an octave plays 200, held at 120: the rest value says nothing about the route. Storing what
    // plays 80 Hz takes the octave back out of 80, not the clamped ratio 100 / 120.
    FakeModel model;
    model.setModRoute(5, ModRoute{ModSource::macro1, *modDestFor(ParamId::tuneHz), 1.0f, {}});
    model.set(ParamId::macro1, 1.0f);
    model.set(ParamId::tuneHz, 100.0f);
    Context ctx(model);
    REQUIRE(restParams(ctx)[ParamId::tuneHz] == Approx(120.0f));
    model.set(ParamId::tuneHz, storeFor(ctx, ParamId::tuneHz, 80.0));
    CHECK(model.get(ParamId::tuneHz) == Approx(40.0f).epsilon(1.0e-5));
    CHECK(restParams(ctx)[ParamId::tuneHz] == Approx(80.0f).epsilon(1.0e-5));
    // A linear one the same way: Punch 0.9 plus 0.4 is held at 1; storing what plays 0.6 stores 0.2.
    model.setModRoute(6, ModRoute{ModSource::macro1, *modDestFor(ParamId::punchAmt), 0.4f, {}});
    model.set(ParamId::punchAmt, 0.9f);
    model.set(ParamId::punchAmt, storeFor(ctx, ParamId::punchAmt, 0.6));
    CHECK(restParams(ctx)[ParamId::punchAmt] == Approx(0.6f).margin(1.0e-5));
}

TEST_CASE("Tune to root puts the hit's base pitch on the root, through the slot and the routes, in Chromatic too",
          "[ui][played][sublink]") {
    // Slot C three semitones down, struck in Chromatic, Tune up a quarter octave by a macro.
    FakeModel model;
    auto pat = model.pattern();
    pat.slots[2].tuneOffsetSt = -3.0f;
    model.setPattern(pat);
    model.set(ParamId::keyTrack, 1.0f);
    model.set(ParamId::activeSlot, 2.0f);
    model.setModRoute(5, ModRoute{ModSource::macro1, *modDestFor(ParamId::tuneHz), 0.25f, {}});
    model.set(ParamId::macro1, 1.0f);
    Context ctx(model);
    struct Root {
        double hz, plays;
    };
    // A root above Tune's reach plays an octave down.
    for (const Root r : {Root{55.0, 55.0}, Root{41.2, 41.2}, Root{130.0, 65.0}}) {
        INFO("root " << r.hz << " Hz");
        const auto tune = tuneForRoot(ctx, r.hz);
        REQUIRE(tune.has_value());
        model.set(ParamId::tuneHz, *tune);
        CHECK(restHit(ctx).baseHz == Approx(r.plays).epsilon(1.0e-4));
        // And the engine plays it.
        for (int i = 0; i < 12; ++i)
            model.refreshVisuals();
        model.strike();
        model.refreshVisuals();
        CHECK(model.visuals().hit.baseHz == Approx(r.plays).epsilon(1.0e-4));
    }
}

TEST_CASE("With Zero-X, the sweep's end lands as near the pointer as any Length can put it", "[ui][played]") {
    FakeModel model;
    REQUIRE(model.loadFile(presetPath("01-neuro-core-52.json")));
    model.set(ParamId::zeroCross, 1.0f);
    model.set(ParamId::tight, 0.3f);
    Context ctx(model);
    const double shrink = 1.0 - 0.42 * 0.3;
    double worstMiss = 0.0, worstUnsnapped = 0.0;
    for (const double end : {0.09, 0.123, 0.157, 0.2, 0.31}) {
        model.set(ParamId::lengthMs, lengthForEnd(ctx, end));
        const double landed = std::abs(restHit(ctx).lengthSec - end);
        // Every Length near the pointer, finely: the best any can do.
        double best = 1.0;
        for (double ms = (end - 0.03) * 1000.0 / shrink; ms <= (end + 0.03) * 1000.0 / shrink; ms += 0.02) {
            model.set(ParamId::lengthMs, static_cast<float>(ms));
            best = std::min(best, std::abs(restHit(ctx).lengthSec - end));
        }
        // The Length that ignores the snap (what the handle stored before): where its end lands.
        model.set(ParamId::lengthMs, storeFor(ctx, ParamId::lengthMs, end * 1000.0 / shrink));
        const double unsnapped = std::abs(restHit(ctx).lengthSec - end);
        INFO("pointer at " << end * 1000.0 << " ms: lands " << landed * 1000.0 << " ms off (best " << best * 1000.0
                           << ", ignoring the snap " << unsnapped * 1000.0 << ")");
        CHECK(landed <= best + 1.0e-4);
        CHECK(landed <= unsnapped + 1.0e-9);
        worstMiss = std::max(worstMiss, landed);
        worstUnsnapped = std::max(worstUnsnapped, unsnapped);
    }
    WARN("Zero-X end handle: worst " << worstMiss * 1000.0 << " ms from the pointer (ignoring the snap: "
                                     << worstUnsnapped * 1000.0 << " ms)");
}

namespace {
// Records what a Context asks to let go of, as a gliding tape would hear it.
struct SettleLog final : hba::kit::Context::Settler {
    std::vector<int> params;
    void settle(int param) override { params.push_back(param); }
};
} // namespace

TEST_CASE("Sub-Link's moves let go of a control gliding on their parameter before they take it", "[ui][sublink]") {
    FakeModel model;
    model.set(ParamId::tuneHz, 60.0f);
    for (int i = 0; i < 14; ++i)
        model.refreshVisuals();
    REQUIRE(model.visuals().scActive);
    Context ctx(model);
    SettleLog log;
    ctx.settlers.push_back(&log);
    tuneToRoot(ctx);
    CHECK(model.get(ParamId::tuneHz) == Approx(49.0f).margin(0.6f)); // the harness's bass
    matchPhase(ctx);
    CHECK(log.params == std::vector<int>{static_cast<int>(ParamId::tuneHz), static_cast<int>(ParamId::startPhase)});
    CHECK(model.openGestures() == 0);
}

TEST_CASE("The LFO's page draws and edits the shape the LFO plays", "[ui][motion]") {
    using hba::dsp::LaneWaveform;
    FakeModel model;
    model.set(ParamId::lfoMode, static_cast<float>(LfoMode::retrig));
    const int lfo = static_cast<int>(Modulator::lfo);
    for (std::size_t s = 0; s < choices::lfoShape.size(); ++s) {
        model.set(ParamId::lfoShape, static_cast<float>(s));
        INFO(choices::lfoShape[s]);
        CHECK(model.stockName(lfo) == choices::lfoShape[s]);
        float drawn = 0.0f;
        if (static_cast<LaneWaveform>(s) == LaneWaveform::drift) { // a random walk has no one cycle to draw
            CHECK_FALSE(model.stockValue(lfo, 0.3, drawn));
            continue;
        }
        const std::array<hba::dsp::LaneConfig, 1> lanes{lfoConfig(model.setValues())};
        const std::array<hba::dsp::Curve, 1> curves{model.modCurve(lfo)};
        const hba::dsp::Curve start = model.stockCurve(lfo);
        for (int k = 0; k < 16; ++k) {
            hba::dsp::LaneClock clock;
            clock.notePpq = (k + 0.37) / 16.0 * lanes[0].rates[static_cast<std::size_t>(lanes[0].rateIndex)];
            const double phase = hba::dsp::resolveLanePhase(lanes, 0, clock);
            const double plays = hba::dsp::evaluateLaneOutput(lanes, curves, 0, clock);
            INFO("phase " << phase);
            REQUIRE(model.stockValue(lfo, phase, drawn));
            CHECK(drawn == Approx(plays).margin(1.0e-6));
            CHECK(hba::dsp::evaluate(start, phase) == Approx(plays).margin(0.01));
        }
    }
}
