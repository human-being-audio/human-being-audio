// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sn/filter_law.h"
#include "sn/modulation.h"
#include "sn/params.h"
#include "sn/preset.h"
#include "sn/shaper_law.h"
#include "sn/spectrum.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

TEST_CASE("Parameter table invariants and formatting round-trip", "[core]") {
    int automatable = 0;
    for (std::size_t i = 0; i < sn::kParamCount; ++i) {
        const auto& s = sn::kParams[i];
        REQUIRE(static_cast<std::size_t>(s.id) == i);
        REQUIRE(!s.key.empty());
        REQUIRE(!s.name.empty());
        REQUIRE(sn::findParam(s.key) == s.id);
        if (s.automatable)
            ++automatable;

        const float normDef = sn::toNormalized(s, s.def);
        REQUIRE(normDef >= -1.0e-5f);
        REQUIRE(normDef <= 1.00001f);
        const float back = sn::fromNormalized(s, normDef);
        CHECK(back == Catch::Approx(s.def).margin(std::max(1.0e-3f, 1.0e-3f * std::abs(s.max - s.min))));

        const std::string text = sn::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = sn::parseValue(s, text);
        REQUIRE(parsed.has_value());
    }
    CHECK(automatable == sn::kAutomatableCount);
    CHECK(automatable <= 64);
}

TEST_CASE("Preset JSON serialization round-trips parameters, macros, routes, and curves", "[core]") {
    sn::Preset p;
    p.name = "Glass Reed";
    p.category = "Keys";
    p.params[sn::ParamId::lowRate] = 2.0f;
    p.params[sn::ParamId::split] = 0.64f;
    p.params[sn::ParamId::shear] = 0.42f;
    p.params[sn::ParamId::filt1Cutoff] = 1850.0f;
    p.params[sn::ParamId::filt2Model] = 5.0f;
    p.macroNames[0] = "Shimmer";
    p.macroNames[7] = "Space";

    const auto dst = sn::findModDest("filt1Cutoff");
    REQUIRE(dst.has_value());
    p.routes[0] = sn::ModRoute{sn::ModSource::macro1, *dst, 0.55f, {}, sn::ModSource::wheel};
    p.routes[0].map.count = 3;
    p.routes[0].map.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[1] = {0.5f, 0.72f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[2] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::smooth};

    const std::string json = sn::serializePreset(p);
    std::string err;
    REQUIRE_FALSE(sn::parsePreset(R"({"format":"other","version":1,"params":{}})"));
    const auto back = sn::parsePreset(json, &err);
    INFO(err);
    REQUIRE(back.has_value());
    CHECK(back->name == p.name);
    CHECK(back->category == p.category);
    CHECK(back->params[sn::ParamId::lowRate] == Catch::Approx(2.0f));
    CHECK(back->params[sn::ParamId::split] == Catch::Approx(0.64f).margin(1e-3f));
    CHECK(back->params[sn::ParamId::filt1Cutoff] == Catch::Approx(1850.0f).margin(1.0f));
    CHECK(back->macroNames[0] == "Shimmer");
    CHECK(back->routes[0].source == sn::ModSource::macro1);
    CHECK(back->routes[0].via == sn::ModSource::wheel);
    CHECK(back->routes[0].amount == Catch::Approx(0.55f).margin(1e-3f));
    CHECK(back->routes[0].map.count == 3);
}

TEST_CASE("Harmonic clocks are integer cycle counts in display, automation and presets", "[core]") {
    using P = sn::ParamId;
    for (auto id : {P::lowRate, P::midRate, P::highRate}) {
        const auto& spec = sn::spec(id);
        REQUIRE(spec.automatable);
        REQUIRE(sn::findModDest(spec.key).has_value());
        for (int i = 0; i <= 16; ++i) {
            const float n = static_cast<float>(i);
            CHECK(sn::parseValue(spec, sn::formatValue(spec, n)) == n);
            CHECK(sn::fromNormalized(spec, sn::toNormalized(spec, n)) == n);
            CHECK(sn::clampValue(spec, n + 0.45f) == n);
        }
    }
}

TEST_CASE("Shaper first antiderivatives match raw nonlinearities numerically", "[core]") {
    constexpr double h = 1.0e-5;
    for (int m = 0; m < static_cast<int>(sn::DriveMode::count); ++m) {
        const auto mode = static_cast<sn::DriveMode>(m);
        for (double u : {-1.8, -1.1, -0.75, -0.25, 0.0, 0.25, 0.75, 1.1, 1.8}) {
            const double deriv = (sn::shaperF1(mode, u + h) - sn::shaperF1(mode, u - h)) / (2.0 * h);
            const double exact = sn::shaperRaw(mode, u);
            CHECK(deriv == Catch::Approx(exact).margin(1.0e-4));
        }
    }
}

TEST_CASE("AdaaShaper handles live DriveMode switches at tiny du and non-finite inputs without spikes", "[core]") {
    sn::AdaaShaper sh;
    sh.reset();
    // Prime in Quartic at x = 0.65, then switch across every mode with tiny du = 1e-5 where a stale F1 would explode!
    double x = 0.65;
    const double y0 = sh.process(sn::DriveMode::quartic, 0.85, x);
    REQUIRE(std::isfinite(y0));
    for (sn::DriveMode m : {sn::DriveMode::cubic, sn::DriveMode::waveWrap, sn::DriveMode::sineClip,
                            sn::DriveMode::quartic, sn::DriveMode::clean, sn::DriveMode::waveWrap}) {
        x += 1.0e-5;
        const double y = sh.process(m, 0.85, x);
        REQUIRE(std::isfinite(y));
        CHECK(std::abs(y) < 1.5);
    }
    CHECK(sh.process(sn::DriveMode::quartic, 0.9, std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK(std::isfinite(sh.process(sn::DriveMode::quartic, 0.9, 1.0e6)));
}

TEST_CASE("Choice parser accepts ergonomic ASCII fallbacks for Unicode symbols", "[core]") {
    const auto q2 = sn::parseValue(sn::spec(sn::ParamId::quality), "2x");
    const auto q4 = sn::parseValue(sn::spec(sn::ParamId::quality), "4X");
    REQUIRE(q2.has_value());
    REQUIRE(q4.has_value());
    CHECK(*q2 == Catch::Approx(1.0f));
    CHECK(*q4 == Catch::Approx(2.0f));

    const auto b12 = sn::parseValue(sn::spec(sn::ParamId::bendRange), "12");
    const auto b12st = sn::parseValue(sn::spec(sn::ParamId::bendRange), "+-12 st");
    const auto b48 = sn::parseValue(sn::spec(sn::ParamId::bendRange), "48 st");
    REQUIRE(b12.has_value());
    REQUIRE(b12st.has_value());
    REQUIRE(b48.has_value());
    CHECK(*b12 == Catch::Approx(2.0f));
    CHECK(*b12st == Catch::Approx(2.0f));
    CHECK(*b48 == Catch::Approx(4.0f));

    const auto rHalf = sn::parseValue(sn::spec(sn::ParamId::mod1Ratio), "/2");
    const auto r2x = sn::parseValue(sn::spec(sn::ParamId::mod1Ratio), "2x");
    REQUIRE(rHalf.has_value());
    REQUIRE(r2x.has_value());
    CHECK(*rHalf == Catch::Approx(2.0f));
    CHECK(*r2x == Catch::Approx(4.0f));
}

TEST_CASE("The clock envelopes include the free partner at every Split setting", "[core][truth]") {
    using Id = sn::ParamId;
    sn::Params p{};
    p[Id::oscAShape] = 1.f / 3;
    p[Id::oscALevel] = 1;
    p[Id::oscBLevel] = 0;
    p[Id::focus] = .5f;
    p[Id::lowGain] = 0;
    p[Id::lowRate] = 7;
    p[Id::shear] = .85f;
    for (float split : {0.f, .25f, .5f, .9f, 1.f}) {
        p[Id::split] = split;
        for (int i = 0; i <= 128; ++i) {
            const double t = i / 128.;
            const auto pair = sn::clockPair(sn::beatPhase(t, p[Id::lowRate], p[Id::shear]), split);
            const auto peaks = sn::previewHarmonics(p, t);
            CHECK(pair.magnitude() * sn::partialGain(p[Id::oscAShape], 3) == Catch::Approx(peaks[2]).margin(1.e-6));
        }
    }
}

TEST_CASE("Drag the Shaper upwards and its point on the curve must keep rising within 0.01 design pixels",
          "[core][truth]") {
    for (int m = 1; m < static_cast<int>(sn::DriveMode::count); ++m) {
        double peak = 0;
        for (int i = 0; i <= 1000; ++i) {
            const double y = sn::evalShaperTransfer(static_cast<sn::DriveMode>(m), i / 1000., sn::kShaperHandleInput);
            peak = std::max(y, peak);
            REQUIRE((peak - y) * 104. <= .01);
        }
    }
}

TEST_CASE("Shaded clock regions start where a pair loses half its power at the quarter bar", "[core][truth]") {
    for (int rate = 0; rate <= 16; ++rate) {
        for (int step = -50; step <= 50; ++step) {
            const double phase = sn::beatPhase(.25, rate, step / 50.);
            const double edge = sn::halfPowerSplit(phase);
            const double amp = sn::clockPair(phase, edge).magnitude();
            if (edge < 1.)
                CHECK(amp * amp == Catch::Approx(.5).margin(1.e-8));
            else
                CHECK(amp * amp >= .5 - 1.e-8);
        }
    }
}

TEST_CASE("An arp rhythm round-trips without padding old presets or discarding steps outside the loop",
          "[core][rhythm]") {
    sn::Preset p;
    const auto length = sn::findParam("arpLength");
    const auto tail = sn::findParam("arpStep16");
    REQUIRE(length);
    REQUIRE(tail);
    const auto plain = sn::serializePreset(p);
    CHECK(plain.find("arpStep") == std::string::npos);
    CHECK(plain.find("arpLength") == std::string::npos);
    p.params[*length] = 4;
    p.params[*tail] = 5;
    const auto edited = sn::serializePreset(p);
    const auto back = sn::parsePreset(edited);
    REQUIRE(back);
    CHECK(back->params[*length] == 4.f);
    CHECK(back->params[*tail] == 5.f);
    CHECK(edited.find("arpStep15") == std::string::npos);
}
