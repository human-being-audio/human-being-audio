// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/engine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

namespace {
constexpr int rate = 48000;
using P = tl::ParamId;
using S = tl::ModSource;
} // namespace

TEST_CASE("Recorded colour separates level, spectrum, pitch and stereo energy, including antiphase tape",
          "[engine][traces]") {
    tl::TapeTraces tape;
    tape.prepare(rate, rate);
    auto feed = [&](double hz, double left, double right) {
        for (int i = 0; i < rate / 8; ++i) {
            const double x = std::sin(2.0 * std::numbers::pi * hz * i / rate);
            tape.push(left * x, right * x);
        }
        tape.read(0, 0);
        return tape.values();
    };
    const auto a = feed(440, 0.5, 0.5);
    CHECK(a[0] == Catch::Approx(0.8495).margin(0.003));
    CHECK(a[1] < 0.25);
    CHECK(a[2] > 0.94);
    CHECK(a[3] == Catch::Approx(0.5).margin(0.002));
    CHECK(a[4] == 0);
    CHECK(a[5] == 0);
    const auto b = feed(110, 0.25, -0.25);
    CHECK(b[2] > 0.94);
    CHECK(b[3] == Catch::Approx(-0.5).margin(0.003));
    CHECK(b[4] == 0);
    CHECK(b[5] > 0.99);
    const auto c = feed(8000, 0, 0.5);
    CHECK(c[1] > 0.9);
    CHECK(c[2] == 0);
    CHECK(c[3] == 0);
    CHECK_FALSE(tape.voiced());
    CHECK(c[4] > 0.99);
    CHECK(c[5] == Catch::Approx(0.5).margin(0.001));
    tape.read(rate / 4, 0);
    CHECK(tape.values() == a);
    CHECK(tape.voiced());
    tape.read(0, 100);
    CHECK(tape.values()[4] > 0);
    CHECK(tape.values()[4] < 0.02);
    tape.clear();
    tape.read(rate / 4, 0);
    CHECK(tape.values() == tl::TraceFrame{});
    CHECK(feed(440, 1.e-7, 0) == tl::TraceFrame{});
    const auto quiet = feed(440, 0.001, 0.001);
    CHECK(tape.voiced());
    CHECK(quiet[3] == Catch::Approx(a[3]).margin(0.002));
}

TEST_CASE("A silent control pad rewinds the recorded pan through a shut gate without changing the playing slot",
          "[engine][traces]") {
    tl::Engine engine;
    engine.prepare(rate);
    auto bank = tl::defaultSlotBank();
    bank[0] = tl::makeSlot("Straight", tl::TimeMove::clean);
    bank[0].gateCurve = {};
    hba::dsp::addPoint(bank[0].gateCurve, {0, -1, 0, hba::dsp::Segment::hold});
    // First quarter at -1x. At +1/8 beat the reader reaches the last eighth of the preceding beat.
    bank[3].cycleOverride = 1;
    auto& path = bank[3].timeCurve;
    path = {};
    hba::dsp::addPoint(path, {0, 1});
    hba::dsp::addPoint(path, {0.25f, 0, 0, hba::dsp::Segment::hold});
    engine.setSlots(bank);
    auto p = tl::Params::defaults();
    p.set(P::traceGlide, 0);
    p.set(P::timeDepth, 0);
    p.set(P::gateDepth, 1);
    p.set(P::macro1, 1);
    tl::ModRoutes routes{};
    routes[0] = tl::makeRoute(S::tapePan, P::tilt, 0.5f);
    routes[1] = tl::makeRoute(S::macro1, P::drive, 0.75f, {}, S::tapeWidth);
    engine.setRoutes(routes);
    constexpr int quarter = rate / 2, samples = quarter + quarter / 8;
    std::vector<float> l(samples), r(samples);
    const auto run = [&](int head, float offset) {
        engine.reset();
        p.set(P::traceHead, static_cast<float>(head));
        p.set(P::traceDelay, offset);
        for (int i = 0; i < samples; ++i) {
            l[static_cast<std::size_t>(i)] = i < quarter ? 0.25f : 0;
            r[static_cast<std::size_t>(i)] = i < quarter ? 0 : 0.25f;
        }
        engine.process(p, {120, 0, true}, l.data(), r.data(), samples);
        const auto& t = engine.telemetry();
        CHECK(t.activeSlot == 0);
        CHECK(t.played[static_cast<std::size_t>(P::drive)] == Catch::Approx(0.375).margin(0.01));
        CHECK(t.traces.count >= 64);
        CHECK(t.traces.past(4, 0) == t.source[tl::kTraceFirst + 4]);
        CHECK(std::abs(l.back()) + std::abs(r.back()) < 1.e-4f);
        return t.played[static_cast<std::size_t>(P::tilt)];
    };
    CHECK(run(0, 0) > 0);
    CHECK(run(1, 0) > 0);
    CHECK(run(5, 0) < 0);
    CHECK(engine.telemetry().traces.delayBeats == Catch::Approx(0.25).margin(0.003));
    CHECK(run(1, 0.25f) < 0);
    CHECK(run(5, -1) > 0);
    CHECK(engine.telemetry().traces.delayBeats == 0);
    engine.reset();
    CHECK(engine.telemetry().traces.count == 0);
    CHECK(engine.telemetry().source[tl::kTraceFirst + 4] == 0);
}

TEST_CASE("A printed tape phrase keeps beat phase, signed peaks and late detail inside the Motion point budget",
          "[engine][traces]") {
    tl::TraceRoll r;
    for (int i = 0; i < 370; ++i) {
        tl::TraceFrame frame{};
        const int at = i % tl::TraceRoll::size;
        frame[4] = at == 251 ? -1.0f : at == 3 ? 1.0f : 0.001f * static_cast<float>(at);
        r.push(frame, at);
    }
    const auto c = tl::traceCurve(r, 4, 4);
    REQUIRE(c.count >= 6);
    CHECK(c.count <= hba::dsp::kMaxCurvePoints);
    double worst = 0;
    for (int j = 0; j < 256; ++j)
        worst = std::max(worst, std::abs(hba::dsp::evaluatePrecise(c, j / 256.) - r.at(4, 256, j)));
    CHECK(worst <= 0.0081);
    CHECK(tl::traceCurve(r, 6, 4).count == 0);
    CHECK(tl::traceCurve(r, 4, 3).count == 0);
    r.clear();
    CHECK(tl::traceCurve(r, 4, 1).count == 0);
    CHECK(r.past(4, 0) == 0);
}
