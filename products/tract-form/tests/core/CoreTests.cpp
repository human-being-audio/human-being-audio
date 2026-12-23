// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tf/filter_law.h"
#include "tf/modulation.h"
#include "tf/params.h"
#include "tf/preset.h"
#include "tf/shaper_law.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

TEST_CASE("Parameter table invariants and formatting round-trip", "[core]") {
    int featured = 0;
    for (std::size_t i = 0; i < tf::kParamCount; ++i) {
        const auto& s = tf::kParams[i];
        REQUIRE(static_cast<std::size_t>(s.id) == i);
        REQUIRE(!s.key.empty());
        REQUIRE(!s.name.empty());
        REQUIRE(tf::findParam(s.key) == s.id);
        if (s.featured)
            ++featured;

        const float normDef = tf::toNormalized(s, s.def);
        REQUIRE(normDef >= -1.0e-5f);
        REQUIRE(normDef <= 1.00001f);
        const float back = tf::fromNormalized(s, normDef);
        CHECK(back == Catch::Approx(s.def).margin(std::max(1.0e-3f, 1.0e-3f * std::abs(s.max - s.min))));

        const std::string text = tf::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = tf::parseValue(s, text);
        REQUIRE(parsed.has_value());
    }
    CHECK(featured == tf::kFeaturedCount);
    CHECK(featured > 0);
    CHECK(tf::kAutomatableCount == 214);
}

TEST_CASE("Preset JSON serialization round-trips parameters, macros, routes, and curves", "[core]") {
    tf::Preset p;
    p.name = "Glass Reed";
    p.category = "Keys";
    p.params[tf::operatorParam(7, tf::OperatorField::center)] = 2.0f;
    p.params[tf::ParamId::algorithm] = 0.64f;
    p.params[tf::ParamId::breath] = 0.42f;
    p.params[tf::ParamId::filt1Cutoff] = 1850.0f;
    p.params[tf::ParamId::filt2Model] = 5.0f;
    p.macroNames[0] = "Shimmer";
    p.macroNames[7] = "Space";

    const auto dst = tf::findModDest("filt1Cutoff");
    REQUIRE(dst.has_value());
    p.routes[0] = tf::ModRoute{tf::ModSource::macro1, *dst, 0.55f, {}, tf::ModSource::wheel};
    p.routes[0].map.count = 3;
    p.routes[0].map.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[1] = {0.5f, 0.72f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[2] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::smooth};

    const std::string json = tf::serializePreset(p);
    std::string err;
    REQUIRE_FALSE(tf::parsePreset(R"({"format":"other","version":1,"params":{}})"));
    const auto back = tf::parsePreset(json, &err);
    INFO(err);
    REQUIRE(back.has_value());
    CHECK(back->name == p.name);
    CHECK(back->category == p.category);
    CHECK(back->params[tf::operatorParam(7, tf::OperatorField::center)] == Catch::Approx(2.0f));
    CHECK(back->params[tf::ParamId::algorithm] == Catch::Approx(0.64f).margin(1e-3f));
    CHECK(back->params[tf::ParamId::filt1Cutoff] == Catch::Approx(1850.0f).margin(1.0f));
    CHECK(back->macroNames[0] == "Shimmer");
    CHECK(back->routes[0].source == tf::ModSource::macro1);
    CHECK(back->routes[0].via == tf::ModSource::wheel);
    CHECK(back->routes[0].amount == Catch::Approx(0.55f).margin(1e-3f));
    CHECK(back->routes[0].map.count == 3);
}

TEST_CASE("All eight pair controls are named matrix destinations after the Live banks", "[core]") {
    using F = tf::OperatorField;
    for (int pair = 0; pair < 8; ++pair) {
        const auto prefix = "op" + std::to_string(pair + 1);
        for (auto f : {F::center, F::bandwidth, F::skirt, F::voiced, F::noise}) {
            const auto id = tf::operatorParam(pair, f);
            const auto& spec = tf::spec(id);
            REQUIRE(spec.key.starts_with(prefix));
            CHECK_FALSE(spec.featured);
            CHECK(tf::Matrix::destFor(id));
        }
    }
    for (auto id : {tf::ParamId::jaw, tf::ParamId::tongue, tf::ParamId::sequence, tf::ParamId::follow}) {
        CHECK(tf::spec(id).featured);
        CHECK(tf::Matrix::destFor(id));
    }
}

TEST_CASE("Shaper first antiderivatives match raw nonlinearities numerically", "[core]") {
    constexpr double h = 1.0e-5;
    for (int m = 0; m < static_cast<int>(tf::DriveMode::count); ++m) {
        const auto mode = static_cast<tf::DriveMode>(m);
        for (double u : {-1.8, -1.1, -0.75, -0.25, 0.0, 0.25, 0.75, 1.1, 1.8}) {
            const double deriv = (tf::shaperF1(mode, u + h) - tf::shaperF1(mode, u - h)) / (2.0 * h);
            const double exact = tf::shaperRaw(mode, u);
            CHECK(deriv == Catch::Approx(exact).margin(1.0e-4));
        }
    }
}

TEST_CASE("AdaaShaper handles live DriveMode switches at tiny du and non-finite inputs without spikes", "[core]") {
    tf::AdaaShaper sh;
    sh.reset();
    // Prime in Quartic at x = 0.65, then switch across every mode with tiny du = 1e-5 where a stale F1 would explode!
    double x = 0.65;
    const double y0 = sh.process(tf::DriveMode::quartic, 0.85, x);
    REQUIRE(std::isfinite(y0));
    for (tf::DriveMode m : {tf::DriveMode::cubic, tf::DriveMode::waveWrap, tf::DriveMode::sineClip,
                            tf::DriveMode::quartic, tf::DriveMode::clean, tf::DriveMode::waveWrap}) {
        x += 1.0e-5;
        const double y = sh.process(m, 0.85, x);
        REQUIRE(std::isfinite(y));
        CHECK(std::abs(y) < 1.5);
    }
    CHECK(sh.process(tf::DriveMode::quartic, 0.9, std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK(std::isfinite(sh.process(tf::DriveMode::quartic, 0.9, 1.0e6)));
}

TEST_CASE("Choice parser accepts ergonomic ASCII fallbacks for Unicode symbols", "[core]") {
    const auto q2 = tf::parseValue(tf::spec(tf::ParamId::quality), "2x");
    const auto q4 = tf::parseValue(tf::spec(tf::ParamId::quality), "4X");
    REQUIRE(q2.has_value());
    REQUIRE(q4.has_value());
    CHECK(*q2 == Catch::Approx(1.0f));
    CHECK(*q4 == Catch::Approx(2.0f));

    const auto b12 = tf::parseValue(tf::spec(tf::ParamId::bendRange), "12");
    const auto b12st = tf::parseValue(tf::spec(tf::ParamId::bendRange), "+-12 st");
    const auto b48 = tf::parseValue(tf::spec(tf::ParamId::bendRange), "48 st");
    REQUIRE(b12.has_value());
    REQUIRE(b12st.has_value());
    REQUIRE(b48.has_value());
    CHECK(*b12 == Catch::Approx(2.0f));
    CHECK(*b12st == Catch::Approx(2.0f));
    CHECK(*b48 == Catch::Approx(4.0f));

    const auto rHalf = tf::parseValue(tf::spec(tf::ParamId::mod1Ratio), "/2");
    const auto r2x = tf::parseValue(tf::spec(tf::ParamId::mod1Ratio), "2x");
    REQUIRE(rHalf.has_value());
    REQUIRE(r2x.has_value());
    CHECK(*rHalf == Catch::Approx(2.0f));
    CHECK(*r2x == Catch::Approx(4.0f));
}

TEST_CASE("Drag the Shaper upwards and its point on the curve must keep rising within 0.01 design pixels",
          "[core][truth]") {
    for (int m = 1; m < static_cast<int>(tf::DriveMode::count); ++m) {
        double peak = 0;
        for (int i = 0; i <= 1000; ++i) {
            const double y = tf::evalShaperTransfer(static_cast<tf::DriveMode>(m), i / 1000., tf::kShaperHandleInput);
            peak = std::max(y, peak);
            REQUIRE((peak - y) * 104. <= .01);
        }
    }
}
