#include "tf/curve.h"
#include "tf/modulation.h"
#include "tf/modulators.h"
#include "tf/params.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <array>
#include <cmath>
#include <random>

using Catch::Approx;
using namespace tf;

TEST_CASE("an empty curve is zero and a single point is constant") {
    Curve curve;
    CHECK(evaluate(curve, 0.3) == 0.0f);
    addPoint(curve, { 0.4f, 0.7f });
    CHECK(evaluate(curve, 0.0) == Approx(0.7f));
    CHECK(evaluate(curve, 0.9) == Approx(0.7f));
}

TEST_CASE("a curve passes through its points and wraps") {
    const Curve curve = curves::make({ { 0.1f, -0.5f }, { 0.5f, 1.0f }, { 0.8f, 0.2f } });
    CHECK(evaluate(curve, 0.1) == Approx(-0.5f));
    CHECK(evaluate(curve, 0.5) == Approx(1.0f));
    CHECK(evaluate(curve, 0.8) == Approx(0.2f));
    CHECK(evaluate(curve, 0.3) == Approx(0.25f));

    // The last segment runs from 0.8 round to 0.1 of the next cycle.
    CHECK(evaluate(curve, 0.95) == Approx(0.2f + (-0.5f - 0.2f) * 0.5f));
    CHECK(evaluate(curve, 0.0) == Approx(0.2f + (-0.5f - 0.2f) * (0.2f / 0.3f)).margin(1e-5));
    CHECK(evaluate(curve, 1.3) == Approx(evaluate(curve, 0.3)));
    CHECK(evaluate(curve, -0.7) == Approx(evaluate(curve, 0.3)));
}

TEST_CASE("hold segments step and smooth segments are flat at their ends") {
    const Curve steps = curves::square();
    CHECK(evaluate(steps, 0.0) == 1.0f);
    CHECK(evaluate(steps, 0.49) == 1.0f);
    CHECK(evaluate(steps, 0.5) == -1.0f);
    CHECK(evaluate(steps, 0.99) == -1.0f);

    const Curve smooth = curves::make({ { 0.0f, -1.0f, 0.0f, Segment::smooth }, { 0.5f, 1.0f, 0.0f, Segment::smooth } });
    CHECK(evaluate(smooth, 0.25) == Approx(0.0f).margin(1e-6));
    CHECK(evaluate(smooth, 0.01) - evaluate(smooth, 0.0) < 0.01f);
    CHECK(evaluate(smooth, 0.5) - evaluate(smooth, 0.49) < 0.01f);
}

TEST_CASE("tension bends a line either way and never leaves its end values") {
    const auto tension = GENERATE(-1.0f, -0.5f, 0.5f, 1.0f);
    const Curve curve = curves::make({ { 0.0f, 0.0f, tension }, { 0.5f, 1.0f, 0.0f, Segment::hold } });
    const float middle = evaluate(curve, 0.25);
    if (tension < 0.0f) CHECK(middle > 0.5f); else CHECK(middle < 0.5f);
    for (int i = 0; i <= 50; ++i) {
        const float y = evaluate(curve, 0.5 * i / 50.0);
        CHECK(y >= 0.0f);
        CHECK(y <= 1.0f);
    }
}

TEST_CASE("the starting curves match the built-in modulator shapes") {
    struct Pair {
        ModShape shape;
        Curve curve;
        float tolerance;
    };
    const auto pair =
        GENERATE(Pair{ModShape::sine, curves::sine(), 1e-5f}, Pair{ModShape::triangle, curves::triangle(), 1e-4f},
                 Pair{ModShape::rampUp, curves::rampUp(), 1e-3f}, Pair{ModShape::rampDown, curves::rampDown(), 1e-3f},
                 Pair{ModShape::square, curves::square(), 1e-6f});
    // Stay off the discontinuities, where the two definitions may jump a sample apart.
    for (int i = 1; i < 200; ++i) {
        const double phase = i / 200.0;
        if (std::abs(phase - 0.5) < 0.006) continue;
        CAPTURE(static_cast<int>(pair.shape), phase);
        CHECK(evaluate(pair.curve, phase) == Approx(modShapeValue(pair.shape, phase, 0)).margin(pair.tolerance));
    }
}

TEST_CASE("editing keeps points sorted, in range and within capacity") {
    std::mt19937 random(7);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);

    Curve curve;
    for (int i = 0; i < 100; ++i) {
        const int action = static_cast<int>(unit(random) * 3.0f);
        if (action == 0)
            addPoint(curve, { unit(random) * 1.4f - 0.2f, unit(random) * 3.0f - 1.5f });
        else if (action == 1 && curve.count > 0)
            removePoint(curve, static_cast<int>(unit(random) * static_cast<float>(curve.count)));
        else if (curve.count > 0)
            movePoint(curve, static_cast<int>(unit(random) * static_cast<float>(curve.count)), unit(random) * 1.4f - 0.2f,
                      unit(random) * 3.0f - 1.5f);

        REQUIRE(curve.count >= 0);
        REQUIRE(curve.count <= kMaxCurvePoints);
        for (int p = 0; p < curve.count; ++p) {
            const auto& point = curve.points[static_cast<std::size_t>(p)];
            REQUIRE(point.x >= 0.0f);
            REQUIRE(point.x < 1.0f);
            REQUIRE(point.y >= -1.0f);
            REQUIRE(point.y <= 1.0f);
            if (p > 0) REQUIRE(point.x >= curve.points[static_cast<std::size_t>(p - 1)].x);
        }
        const float value = evaluate(curve, unit(random));
        REQUIRE(std::isfinite(value));
        REQUIRE(std::abs(value) <= 1.0f);
    }

    // A full curve refuses more points, and the last point cannot be removed.
    Curve full;
    for (int i = 0; i < kMaxCurvePoints; ++i) CHECK(addPoint(full, { static_cast<float>(i) / kMaxCurvePoints, 0.0f }) >= 0);
    CHECK(addPoint(full, { 0.5f, 0.5f }) == -1);
    Curve one = curves::make({ { 0.2f, 0.3f } });
    removePoint(one, 0);
    CHECK(one.count == 1);
}

TEST_CASE("a modulator follows another's shape at a ratio, and loops fall back") {
    Params params = Params::defaults();
    const ModCurves curves = defaultModCurves();
    const auto at = [](double ppq) { return LaneClock{ppq, 0.0, 0.0, 0.0}; };

    // Modulator 2 follows modulator 1 at twice its rate.
    params[modParam(0, ModField::rate)] = 5.0f; // 1 bar
    params[modParam(0, ModField::shape)] = static_cast<float>(ModShape::rampUp);
    params[modParam(0, ModField::phase)] = 0.0f;
    params[modParam(1, ModField::follow)] = 1.0f; // Mod 1
    params[modParam(1, ModField::ratio)] = 4.0f;  // x2
    params[modParam(1, ModField::phase)] = 0.0f;
    params[modParam(1, ModField::shape)] = static_cast<float>(ModShape::square); // ignored while following

    CHECK(modLeader(params, 1) == 0);
    CHECK(modLengthQuarters(params, 0) == 4.0);
    CHECK(modLengthQuarters(params, 1) == 2.0);
    CHECK(modOutput(params, curves, 0, at(1.0)) == Approx(-0.5));
    CHECK(modOutput(params, curves, 1, at(1.0)) == Approx(0.0)); // halfway through its own, shorter cycle
    CHECK(modOutput(params, curves, 1, at(0.5)) == Approx(modOutput(params, curves, 0, at(1.0))));

    // A chain resolves to its end; a loop falls back to the modulator itself.
    params[modParam(2, ModField::follow)] = 2.0f; // Mod 2, which follows Mod 1
    CHECK(modLeader(params, 2) == 0);
    params[modParam(0, ModField::follow)] = 3.0f; // Mod 1 follows Mod 3: a loop
    CHECK(modLeader(params, 0) == 0);
    CHECK(modLeader(params, 2) == 2);
    // Modulator 6 can lead too.
    params[modParam(0, ModField::follow)] = 0.0f;
    params[modParam(3, ModField::follow)] = 6.0f;
    CHECK(modLeader(params, 3) == 5);
}

TEST_CASE("a Custom modulator plays its drawn curve and sends depth times Motion") {
    Params params = Params::defaults();
    ModCurves curves = defaultModCurves();
    curves[2] = curves::make({ { 0.0f, 0.25f, 0.0f, Segment::hold }, { 0.5f, -0.75f, 0.0f, Segment::hold } });
    const auto at = [](double ppq) { return LaneClock{ppq, 0.0, 0.0, 0.0}; };

    params[modParam(2, ModField::shape)] = static_cast<float>(ModShape::custom);
    params[modParam(2, ModField::rate)] = 7.0f; // 1/4
    params[modParam(2, ModField::phase)] = 0.0f;
    params[modParam(2, ModField::depth)] = -0.5f;
    params[ParamId::motion] = 0.8f;

    CHECK(modOutput(params, curves, 2, at(0.25)) == Approx(0.25));
    CHECK(modOutput(params, curves, 2, at(0.75)) == Approx(-0.75));
    CHECK(modSend(params, curves, 2, at(0.75)) == Approx(-0.75 * -0.5 * 0.8));
    params[modParam(2, ModField::on)] = 0.0f;
    CHECK(modSend(params, curves, 2, at(0.75)) == 0.0);
}

TEST_CASE("Envelope plays once, holds at its sustain point or loops to it, and releases from it") {
    Params params = Params::defaults();
    params[modParam(0, ModField::mode)] = static_cast<float>(ModMode::oneShot); // Envelope
    params[modParam(0, ModField::shape)] = static_cast<float>(ModShape::rampUp);
    params[modParam(0, ModField::rate)] = 5.0f; // 1 bar: 4 quarters
    params[modParam(0, ModField::phase)] = 0.0f;
    const auto phase = [&](double notePpq, double releasePpq = -1.0) {
        return modPhase(params, 0, {0.0, notePpq, 0.0, 0.0, releasePpq});
    };

    // Sustain at the end: 1-Shot exactly, and a release changes nothing.
    CHECK(phase(1.0) == Approx(0.25));
    CHECK(phase(9.0) == Approx(1.0).margin(1e-5));
    CHECK(phase(2.0, 1.0) == Approx(0.5));

    // Sustain at 0.5: it holds there while the note is held...
    params[modParam(0, ModField::sustain)] = 0.5f;
    CHECK(phase(1.0) == Approx(0.25));
    CHECK(phase(3.0) == Approx(0.5));
    CHECK(phase(30.0) == Approx(0.5));
    // ...and from the release plays on from 0.5 to the end at the same speed, then holds the end.
    CHECK(phase(31.0, 30.0) == Approx(0.75));
    CHECK(phase(40.0, 30.0) == Approx(1.0).margin(1e-5));
    // A release before the sustain point goes straight to the release segment.
    CHECK(phase(1.5, 1.0) == Approx(0.625));
    // With Loop it runs from the start to the sustain point and round again while held.
    params[modParam(0, ModField::loop)] = 1.0f;
    CHECK(phase(3.0) == Approx(0.25));
    CHECK(phase(5.0) == Approx(0.25));
    CHECK(phase(6.0, 5.5) == Approx(0.625));

    // The ADSR shape: up, down to its plateau, the plateau, and down to zero.
    CHECK(modShapeValue(ModShape::adsr, 0.0, 0) == Approx(0.0));
    CHECK(modShapeValue(ModShape::adsr, 0.1, 0) == Approx(1.0));
    CHECK(modShapeValue(ModShape::adsr, 0.5, 0) == Approx(0.6));
    CHECK(modShapeValue(ModShape::adsr, 0.85, 0) == Approx(0.3));
}

TEST_CASE("Drift wanders smoothly within -1..1 and repeats for the same clock") {
    Params params = Params::defaults();
    const ModCurves curves = defaultModCurves();
    params[modParam(0, ModField::shape)] = static_cast<float>(ModShape::drift);
    params[modParam(0, ModField::rate)] = 5.0f; // 1 bar
    params[modParam(0, ModField::phase)] = 0.0f;
    double previous = modOutput(params, curves, 0, {0.0, 0.0, 0.0, 0.0});
    double lo = previous, hi = previous, steepest = 0.0;
    for (int i = 1; i <= 64 * 100; ++i) {
        const double ppq = i * 0.01; // 64 bars
        const double v = modOutput(params, curves, 0, {ppq, 0.0, 0.0, 0.0});
        REQUIRE(std::abs(v) <= 1.0);
        steepest = std::max(steepest, std::abs(v - previous));
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        previous = v;
    }
    CHECK(hi - lo > 1.0);   // it goes places
    CHECK(steepest < 0.02); // without a step: at most 1.5 x a full swing per cycle
    CHECK(modOutput(params, curves, 0, {17.3, 0.0, 0.0, 0.0}) == modOutput(params, curves, 0, {17.3, 0.0, 0.0, 0.0}));
    // In a mode that restarts on notes it walks differently for each note's seed, the same for the same seed.
    params[modParam(0, ModField::mode)] = static_cast<float>(ModMode::retrig);
    const auto noteA = modOutput(params, curves, 0, {0.0, 6.0, 0.0, 0.0, -1.0, 11U});
    CHECK(noteA == modOutput(params, curves, 0, {0.0, 6.0, 0.0, 0.0, -1.0, 11U}));
    CHECK(noteA != modOutput(params, curves, 0, {0.0, 6.0, 0.0, 0.0, -1.0, 12U}));
}

TEST_CASE("every continuous parameter but the macros and Free rates is a destination, with its reach") {
    int dests = 0;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        const auto& s = kParams[i];
        CAPTURE(s.key);
        const auto dest = modDestFor(id);
        const bool macro = i < static_cast<std::size_t>(kMacroCount);
        const bool freeRate = s.unit == Unit::hz && s.key.substr(0, 3) == "mod";
        CHECK(dest.has_value() == (s.kind == ParamKind::continuous && !macro && !freeRate));
        if (!dest)
            continue;
        ++dests;
        const auto& info = modDestInfo(*dest);
        CHECK(info.param == id);
        CHECK(info.reach > 0.0);
        CHECK(info.scale != ModScale::none);
        CHECK(info.scale != ModScale::automatic);
    }
    CHECK(dests == kModDestCount);
    // The 1.x lane spans: two octaves of Reach and Sculpt, half the range of an amount, 18 semitones of
    // Shift, 90 degrees of the voices' phases, 180 of Fit.
    const auto reach = [](ParamId id) { return modDestInfo(*modDestFor(id)).reach; };
    CHECK(reach(ParamId::reach) == 2.0);
    CHECK(reach(ParamId::sculpt) == 2.0);
    CHECK(reach(ParamId::drive) == 0.5);
    CHECK(reach(ParamId::tractShift) == 18.0);
    CHECK(reach(ParamId::aPhase) == 90.0);
    CHECK(reach(ParamId::fit) == 180.0);
    CHECK(modDestInfo(*modDestFor(ParamId::ampRelease)).scale == ModScale::octaves);
}

TEST_CASE("routes on one destination add up; octaves multiply, wraps wrap, the rest is clamped") {
    Params params = Params::defaults();
    params[ParamId::reach] = 16.0f;
    params[ParamId::morph] = 0.5f;
    params[ParamId::fit] = 300.0f;
    ModRoutes routes{};
    routes[0] = {ModSource::mod1, *modDestFor(ParamId::reach), 0.5f};
    routes[1] = {ModSource::mod2, *modDestFor(ParamId::reach), 0.5f};
    routes[2] = {ModSource::mod3, *modDestFor(ParamId::morph), -1.0f};
    routes[3] = {ModSource::macro1, *modDestFor(ParamId::fit), 1.0f};
    routes[4] = {ModSource::mod4, *modDestFor(ParamId::morph), 0.0f}; // amount 0: inert
    ModSourceValues sources{};
    sources[static_cast<std::size_t>(ModSource::mod1)] = 0.5;
    sources[static_cast<std::size_t>(ModSource::mod2)] = 0.5;
    sources[static_cast<std::size_t>(ModSource::mod3)] = 1.0;
    sources[static_cast<std::size_t>(ModSource::mod4)] = 1.0;
    sources[static_cast<std::size_t>(ModSource::macro1)] = 0.5;
    const auto moved = modulated(params, routes, sources);
    CHECK(moved[ParamId::reach] == Approx(32.0f)); // half of two octaves up
    CHECK(moved[ParamId::morph] == Approx(0.0f));  // 0.5 - 0.5
    CHECK(moved[ParamId::fit] == Approx(30.0f));   // 300 + 90, round to 30
    CHECK(moved[ParamId::coupling] == params[ParamId::coupling]);
    sources[static_cast<std::size_t>(ModSource::mod3)] = -1.0;
    CHECK(modulated(params, routes, sources)[ParamId::morph] == Approx(1.0f));
    sources[static_cast<std::size_t>(ModSource::mod1)] = -4.0;
    CHECK(modulated(params, routes, sources)[ParamId::reach] == Approx(spec(ParamId::reach).min));
}

// ---- Response maps ------------------------------------------------------------------------------

namespace {
std::size_t destOf(ParamId id) { return static_cast<std::size_t>(*modDestFor(id)); }
} // namespace

TEST_CASE("a route without a map sends exactly its source times its amount, for every source") {
    // The sum routes made before maps, bit for bit: a session or preset without maps plays as it did.
    const double values[] = {-4.0, -1.0, -0.73, -0.25, 0.0, 0.1, 0.5, 0.999, 1.0, 3.0};
    const float amounts[] = {0.37f, -0.81f, 1.0f, 0.0f};
    const ParamId dests[] = {ParamId::morph, ParamId::reach, ParamId::morph, ParamId::fit};
    for (int s = 0; s < kModSourceCount; ++s) {
        const auto source = static_cast<ModSource>(s);
        CAPTURE(modSourceInfo(source).name);
        ModRoutes routes{};
        for (std::size_t r = 0; r < 4; ++r)
            routes[r] = {source, *modDestFor(dests[r]), amounts[r]};
        for (const double v : values) {
            CAPTURE(v);
            ModSourceValues sources{};
            sources.fill(0.6);
            sources[static_cast<std::size_t>(s)] = v;
            std::array<double, kModDestCount> before{};
            std::array<double, kModSlotCount> beforeSend{};
            std::array<float, kModSlotCount> beforeSends{};
            for (std::size_t r = 0; r < routes.size(); ++r) {
                const auto& route = routes[r];
                if (!route.active())
                    continue;
                beforeSend[r] = sources[static_cast<std::size_t>(route.source)] * static_cast<double>(route.amount);
                before[static_cast<std::size_t>(route.dest)] += beforeSend[r];
                beforeSends[r] = static_cast<float>(beforeSend[r]);
            }
            std::array<float, kModSlotCount> sends{};
            CHECK(modSums(routes, sources, sends) == before);
            CHECK(modSums(routes, sources) == before);
            CHECK(sends == beforeSends);
            for (std::size_t r = 0; r < 4; ++r)
                CHECK(routeSend(routes[r], sources) == beforeSend[r]);
        }
    }
}

TEST_CASE("a macro route mapped to its second half sends nothing below half and everything at the top") {
    Params params = Params::defaults();
    params[ParamId::morph] = 0.25f;
    ModRoutes routes{};
    routes[0] = {ModSource::macro1, *modDestFor(ParamId::morph), 1.0f}; // Morph's reach: 0.5
    routes[0].map = maps::make({{0.5f, 0.0f}, {1.0f, 1.0f}});
    const auto morphAt = [&](float macro) {
        params[macroParam(0)] = macro;
        return modulated(params, routes, restingSources(params))[ParamId::morph];
    };
    const auto sumAt = [&](float macro) {
        params[macroParam(0)] = macro;
        return modSums(routes, restingSources(params))[destOf(ParamId::morph)];
    };
    for (const float macro : {0.0f, 0.1f, 0.25f, 0.4f, 0.5f}) {
        CAPTURE(macro);
        CHECK(sumAt(macro) == 0.0);
        CHECK(morphAt(macro) == 0.25f);
    }
    CHECK(sumAt(0.75f) == Approx(0.5));
    CHECK(morphAt(0.75f) == Approx(0.5f));
    CHECK(sumAt(1.0f) == Approx(1.0));
    CHECK(morphAt(1.0f) == Approx(0.75f));
    // Unmapped, the same route is halfway at half.
    routes[0].map = {};
    CHECK(sumAt(0.5f) == Approx(0.5));
    CHECK(morphAt(0.5f) == Approx(0.5f));
}

TEST_CASE("a bipolar source is spread across its map: -1 at the left, 0 in the middle, 1 at the right") {
    // A V: the modulator's distance from zero, whichever way it swings, so Width only ever opens.
    ModRoutes routes{};
    routes[0] = {ModSource::mod1, *modDestFor(ParamId::width), 0.5f};
    routes[0].map = maps::make({{0.0f, 1.0f}, {0.5f, 0.0f}, {1.0f, 1.0f}});
    // The same map on a unipolar source reads it from 0 at the left: a macro at 0 sends the full 1.
    routes[1] = {ModSource::macro2, *modDestFor(ParamId::morph), 1.0f};
    routes[1].map = routes[0].map;
    for (const double v : {-1.0, -0.6, -0.2, 0.0, 0.3, 0.8, 1.0}) {
        CAPTURE(v);
        ModSourceValues sources{};
        sources[static_cast<std::size_t>(ModSource::mod1)] = v;
        sources[static_cast<std::size_t>(ModSource::macro2)] = 0.5 * (v + 1.0);
        std::array<float, kModSlotCount> sends{};
        const auto sum = modSums(routes, sources, sends);
        CHECK(sum[destOf(ParamId::width)] == Approx(0.5 * std::abs(v)).margin(1e-6));
        CHECK(sends[0] == Approx(0.5 * std::abs(v)).margin(1e-6));
        CHECK(sum[destOf(ParamId::morph)] == Approx(std::abs(v)).margin(1e-6));
    }
    // Out of range, a source holds the map's ends.
    ModSourceValues wild{};
    wild[static_cast<std::size_t>(ModSource::mod1)] = -3.0;
    CHECK(routeSend(routes[0], wild) == Approx(0.5));
    // A straight map is the identity, whichever kind of source.
    routes[0].map = straightMap(true);
    routes[1].map = straightMap(false);
    for (const double v : {-1.0, -0.3, 0.0, 0.45, 1.0}) {
        ModSourceValues sources{};
        sources[static_cast<std::size_t>(ModSource::mod1)] = v;
        sources[static_cast<std::size_t>(ModSource::macro2)] = std::abs(v);
        CHECK(routeSend(routes[0], sources) == Approx(0.5 * v).margin(1e-6));
        CHECK(routeSend(routes[1], sources) == Approx(std::abs(v)).margin(1e-6));
    }
}

TEST_CASE("the Note source is 0 at MIDI 36, -1 at MIDI 0 and 1 from MIDI 72 up") {
    CHECK(noteSourceValue(36.0) == 0.0);
    CHECK(noteSourceValue(0.0) == -1.0);
    CHECK(noteSourceValue(54.0) == Approx(0.5));
    CHECK(noteSourceValue(72.0) == 1.0);
    CHECK(noteSourceValue(127.0) == 1.0);
}
