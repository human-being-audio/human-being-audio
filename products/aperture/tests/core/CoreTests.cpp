#include "ap/modulation.h"
#include "ap/params.h"
#include "ap/preset.h"
#include "ap/space.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("Every Aperture parameter round-trips format and parseValueText", "[core]") {
    for (const auto& s : ap::kParams) {
        INFO(std::string(s.key));
        const std::string defText = ap::formatValue(s, s.def);
        const auto parsedDef = ap::parseValueText(s, defText);
        REQUIRE(parsedDef.has_value());
        CHECK(*parsedDef == Catch::Approx(s.def).epsilon(0.02).margin(0.02));

        const std::string minText = ap::formatValue(s, s.min);
        const auto parsedMin = ap::parseValueText(s, minText);
        REQUIRE(parsedMin.has_value());
        CHECK(*parsedMin == Catch::Approx(s.min).epsilon(0.02).margin(0.02));

        const std::string maxText = ap::formatValue(s, s.max);
        const auto parsedMax = ap::parseValueText(s, maxText);
        REQUIRE(parsedMax.has_value());
        CHECK(*parsedMax == Catch::Approx(s.max).epsilon(0.02).margin(0.02));
    }
}

TEST_CASE("Aperture presets round-trip JSON cleanly", "[core]") {
    ap::Preset p;
    p.name = "Autonomic Suction";
    p.category = "Suction";
    p.params[ap::ParamId::shape] = 0.85f;
    p.params[ap::ParamId::dvnLength] = 690.0f;
    p.params[ap::ParamId::shimmer] = 0.42f;
    p.params[ap::ParamId::shimmerShift] = static_cast<float>(ap::ShimmerShift::octFifth);
    p.routes[10] = ap::makeRoute(ap::ModSource::mod1, ap::ParamId::size, 0.35f, {}, ap::ModSource::wheel);
    p.macroNames[0] = "Suction";

    const std::string json = ap::serialisePreset(p);
    std::string error;
    const auto loaded = ap::parsePreset(json, &error);
    INFO(error);
    REQUIRE(loaded.has_value());
    CHECK(loaded->name == p.name);
    CHECK(loaded->category == p.category);
    CHECK(loaded->params == p.params);
    CHECK(loaded->routes == p.routes);
    CHECK(loaded->macroNames == p.macroNames);

    // Session serialisation preserves sparse slot positions too.
    ap::ModRoutes sparse{};
    sparse[19] = ap::makeRoute(ap::ModSource::mod2, ap::ParamId::shimmer, 0.5f, {}, ap::ModSource::wheel);
    CHECK(ap::parseRoutes(ap::serialiseRoutes(sparse)) == sparse);
}

TEST_CASE("Equal-power chamber balance preserves sum of squared gains", "[core]") {
    for (double b : {-1.0, -0.5, 0.0, 0.5, 1.0}) {
        const auto [gDvn, gFdn] = ap::chamberGains(b);
        CHECK(gDvn * gDvn + gFdn * gFdn == Catch::Approx(1.0).margin(1.0e-12));
    }
}

TEST_CASE("Pitch bend source normalizes full +-2 semitone travel to +-1.0", "[core]") {
    CHECK(ap::bendSourceValue(0.0) == Catch::Approx(0.0));
    CHECK(ap::bendSourceValue(1.0) == Catch::Approx(0.5));
    CHECK(ap::bendSourceValue(-1.0) == Catch::Approx(-0.5));
    CHECK(ap::bendSourceValue(2.0) == Catch::Approx(1.0));
    CHECK(ap::bendSourceValue(-2.0) == Catch::Approx(-1.0));
    CHECK(ap::bendSourceValue(4.0) == Catch::Approx(1.0));
    CHECK(ap::bendSourceValue(-4.0) == Catch::Approx(-1.0));
}
