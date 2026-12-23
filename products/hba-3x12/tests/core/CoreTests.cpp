// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "hx/filter_law.h"
#include "hx/modulation.h"
#include "hx/params.h"
#include "hx/preset.h"
#include "hx/shaper_law.h"
#include "hx/spectrum.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

TEST_CASE("Parameter table invariants and formatting round-trip", "[core]") {
    int featured = 0;
    for (std::size_t i = 0; i < hx::kParamCount; ++i) {
        const auto& s = hx::kParams[i];
        REQUIRE(static_cast<std::size_t>(s.id) == i);
        REQUIRE(!s.key.empty());
        REQUIRE(!s.name.empty());
        REQUIRE(hx::findParam(s.key) == s.id);
        if (s.featured)
            ++featured;

        const float normDef = hx::toNormalized(s, s.def);
        REQUIRE(normDef >= -1.0e-5f);
        REQUIRE(normDef <= 1.00001f);
        const float back = hx::fromNormalized(s, normDef);
        CHECK(back == Catch::Approx(s.def).margin(std::max(1.0e-3f, 1.0e-3f * std::abs(s.max - s.min))));

        const std::string text = hx::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = hx::parseValue(s, text);
        REQUIRE(parsed.has_value());
    }
    CHECK(featured == hx::kFeaturedCount);
    CHECK(featured > 0);
    CHECK(hx::kAutomatableCount == 161);
}

TEST_CASE("Preset JSON serialization round-trips parameters, macros, routes, and curves", "[core]") {
    hx::Preset p;
    p.name = "Glass Reed";
    p.category = "Keys";
    p.params[hx::ParamId::lowRate] = 2.0f;
    p.params[hx::ParamId::split] = 0.64f;
    p.params[hx::ParamId::shear] = 0.42f;
    p.params[hx::ParamId::filt1Cutoff] = 1850.0f;
    p.params[hx::ParamId::filt2Model] = 5.0f;
    p.macroNames[0] = "Shimmer";
    p.macroNames[7] = "Space";

    const auto dst = hx::findModDest("filt1Cutoff");
    REQUIRE(dst.has_value());
    p.routes[0] = hx::ModRoute{hx::ModSource::macro1, *dst, 0.55f, {}, hx::ModSource::wheel};
    p.routes[0].map.count = 3;
    p.routes[0].map.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[1] = {0.5f, 0.72f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[2] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::smooth};

    const std::string json = hx::serializePreset(p);
    std::string err;
    REQUIRE_FALSE(hx::parsePreset(R"({"format":"other","version":1,"params":{}})"));
    const auto back = hx::parsePreset(json, &err);
    INFO(err);
    REQUIRE(back.has_value());
    CHECK(back->name == p.name);
    CHECK(back->category == p.category);
    CHECK(back->params[hx::ParamId::lowRate] == Catch::Approx(2.0f));
    CHECK(back->params[hx::ParamId::split] == Catch::Approx(0.64f).margin(1e-3f));
    CHECK(back->params[hx::ParamId::filt1Cutoff] == Catch::Approx(1850.0f).margin(1.0f));
    CHECK(back->macroNames[0] == "Shimmer");
    CHECK(back->routes[0].source == hx::ModSource::macro1);
    CHECK(back->routes[0].via == hx::ModSource::wheel);
    CHECK(back->routes[0].amount == Catch::Approx(0.55f).margin(1e-3f));
    CHECK(back->routes[0].map.count == 3);
}

TEST_CASE("Harmonic clocks are integer cycle counts in display, automation and presets", "[core]") {
    using P = hx::ParamId;
    for (auto id : {P::lowRate, P::midRate, P::highRate}) {
        const auto& spec = hx::spec(id);
        REQUIRE(spec.featured);
        REQUIRE(hx::findModDest(spec.key).has_value());
        for (int i = 0; i <= 16; ++i) {
            const float n = static_cast<float>(i);
            CHECK(hx::parseValue(spec, hx::formatValue(spec, n)) == n);
            CHECK(hx::fromNormalized(spec, hx::toNormalized(spec, n)) == n);
            CHECK(hx::clampValue(spec, n + 0.45f) == n);
        }
    }
}

TEST_CASE("Shaper first antiderivatives match raw nonlinearities numerically", "[core]") {
    constexpr double h = 1.0e-5;
    for (int m = 0; m < static_cast<int>(hx::DriveMode::count); ++m) {
        const auto mode = static_cast<hx::DriveMode>(m);
        for (double u : {-1.8, -1.1, -0.75, -0.25, 0.0, 0.25, 0.75, 1.1, 1.8}) {
            const double deriv = (hx::shaperF1(mode, u + h) - hx::shaperF1(mode, u - h)) / (2.0 * h);
            const double exact = hx::shaperRaw(mode, u);
            CHECK(deriv == Catch::Approx(exact).margin(1.0e-4));
        }
    }
}

TEST_CASE("AdaaShaper handles live DriveMode switches at tiny du and non-finite inputs without spikes", "[core]") {
    hx::AdaaShaper sh;
    sh.reset();
    // Prime in Quartic at x = 0.65, then switch across every mode with tiny du = 1e-5 where a stale F1 would explode!
    double x = 0.65;
    const double y0 = sh.process(hx::DriveMode::quartic, 0.85, x);
    REQUIRE(std::isfinite(y0));
    for (hx::DriveMode m : {hx::DriveMode::cubic, hx::DriveMode::waveWrap, hx::DriveMode::sineClip,
                            hx::DriveMode::quartic, hx::DriveMode::clean, hx::DriveMode::waveWrap}) {
        x += 1.0e-5;
        const double y = sh.process(m, 0.85, x);
        REQUIRE(std::isfinite(y));
        CHECK(std::abs(y) < 1.5);
    }
    CHECK(sh.process(hx::DriveMode::quartic, 0.9, std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK(std::isfinite(sh.process(hx::DriveMode::quartic, 0.9, 1.0e6)));
}

TEST_CASE("Choice parser accepts ergonomic ASCII fallbacks for Unicode symbols", "[core]") {
    const auto q2 = hx::parseValue(hx::spec(hx::ParamId::quality), "2x");
    const auto q4 = hx::parseValue(hx::spec(hx::ParamId::quality), "4X");
    REQUIRE(q2.has_value());
    REQUIRE(q4.has_value());
    CHECK(*q2 == Catch::Approx(1.0f));
    CHECK(*q4 == Catch::Approx(2.0f));

    const auto b12 = hx::parseValue(hx::spec(hx::ParamId::bendRange), "12");
    const auto b12st = hx::parseValue(hx::spec(hx::ParamId::bendRange), "+-12 st");
    const auto b48 = hx::parseValue(hx::spec(hx::ParamId::bendRange), "48 st");
    REQUIRE(b12.has_value());
    REQUIRE(b12st.has_value());
    REQUIRE(b48.has_value());
    CHECK(*b12 == Catch::Approx(2.0f));
    CHECK(*b12st == Catch::Approx(2.0f));
    CHECK(*b48 == Catch::Approx(4.0f));

    const auto rHalf = hx::parseValue(hx::spec(hx::ParamId::mod1Ratio), "/2");
    const auto r2x = hx::parseValue(hx::spec(hx::ParamId::mod1Ratio), "2x");
    REQUIRE(rHalf.has_value());
    REQUIRE(r2x.has_value());
    CHECK(*rHalf == Catch::Approx(2.0f));
    CHECK(*r2x == Catch::Approx(4.0f));
}

TEST_CASE("The clock envelopes include the free partner at every Split setting", "[core][truth]") {
    using Id = hx::ParamId;
    hx::Params p{};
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
            const auto pair = hx::clockPair(hx::beatPhase(t, p[Id::lowRate], p[Id::shear]), split);
            const auto peaks = hx::previewHarmonics(p, t);
            CHECK(pair.magnitude() * hx::partialGain(p[Id::oscAShape], 3) == Catch::Approx(peaks[2]).margin(1.e-6));
        }
    }
}

TEST_CASE("Drag the Shaper upwards and its point on the curve must keep rising within 0.01 design pixels",
          "[core][truth]") {
    for (int m = 1; m < static_cast<int>(hx::DriveMode::count); ++m) {
        double peak = 0;
        for (int i = 0; i <= 1000; ++i) {
            const double y = hx::evalShaperTransfer(static_cast<hx::DriveMode>(m), i / 1000., hx::kShaperHandleInput);
            peak = std::max(y, peak);
            REQUIRE((peak - y) * 104. <= .01);
        }
    }
}

TEST_CASE("Shaded clock regions start where a pair loses half its power at the quarter bar", "[core][truth]") {
    for (int rate = 0; rate <= 16; ++rate) {
        for (int step = -50; step <= 50; ++step) {
            const double phase = hx::beatPhase(.25, rate, step / 50.);
            const double edge = hx::halfPowerSplit(phase);
            const double amp = hx::clockPair(phase, edge).magnitude();
            if (edge < 1.)
                CHECK(amp * amp == Catch::Approx(.5).margin(1.e-8));
            else
                CHECK(amp * amp >= .5 - 1.e-8);
        }
    }
}

TEST_CASE("An arp rhythm round-trips without padding old presets or discarding steps outside the loop",
          "[core][rhythm]") {
    hx::Preset p;
    const auto length = hx::findParam("arpLength");
    const auto tail = hx::findParam("arpStep16");
    REQUIRE(length);
    REQUIRE(tail);
    const auto plain = hx::serializePreset(p);
    CHECK(plain.find("arpStep") == std::string::npos);
    CHECK(plain.find("arpLength") == std::string::npos);
    p.params[*length] = 4;
    p.params[*tail] = 5;
    const auto edited = hx::serializePreset(p);
    const auto back = hx::parsePreset(edited);
    REQUIRE(back);
    CHECK(back->params[*length] == 4.f);
    CHECK(back->params[*tail] == 5.f);
    CHECK(edited.find("arpStep15") == std::string::npos);
}
