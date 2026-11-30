// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/params.h"
#include "vl/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string_view>

TEST_CASE("Valence parameter table is complete, unique, and round-trips normalization", "[core]") {
    std::set<std::string_view> keys;
    for (std::size_t i = 0; i < vl::kParamCount; ++i) {
        const auto& s = vl::kParams[i];
        CHECK(static_cast<std::size_t>(s.id) == i);
        CHECK(keys.insert(s.key).second);
        CHECK(vl::findParam(s.key) == s.id);
        CHECK(s.def >= s.min);
        CHECK(s.def <= s.max);

        const float n = vl::toNormalised(s, s.def);
        CHECK(n >= 0.0f);
        CHECK(n <= 1.0f);
        const float back = vl::fromNormalised(s, n);
        CHECK(back == Catch::Approx(s.def).margin(1.0e-3f * (s.max - s.min) + 1.0e-4f));
        CHECK_FALSE(vl::formatValue(s, s.def).empty());
    }
}

TEST_CASE("Valence preset JSON serializes and parses losslessly", "[core]") {
    vl::Preset p;
    p.name = "Test HyperLead";
    p.category = "Leads";
    p.params[vl::ParamId::cutoff1] = 4200.0f;
    p.params[vl::ParamId::hyperDensity] = 7.5f;
    p.params[vl::ParamId::satType] = static_cast<float>(vl::SatType::parabolicC1);
    p.params[vl::ParamId::vintageAir] = 1.0f;

    const std::string json = vl::serialisePreset(p);
    std::string err;
    const auto parsed = vl::parsePreset(json, &err);
    INFO("parse error: " << err);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == p.name);
    CHECK(parsed->category == p.category);
    CHECK(parsed->params[vl::ParamId::cutoff1] == Catch::Approx(4200.0f).margin(0.5f));
    CHECK(parsed->params[vl::ParamId::hyperDensity] == Catch::Approx(7.5f).margin(0.01f));
    CHECK(parsed->params.choice(vl::ParamId::satType) == static_cast<int>(vl::SatType::parabolicC1));
    CHECK(parsed->params.flag(vl::ParamId::vintageAir));
}
