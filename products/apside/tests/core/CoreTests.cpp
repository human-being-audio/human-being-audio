// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "aps/filter_law.h"
#include "aps/modulation.h"
#include "aps/param_help.h"
#include "aps/params.h"
#include "aps/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>

TEST_CASE("Apside parameter table invariants hold", "[core]") {
    CHECK(aps::kParamCount > aps::kFeaturedCount);
    CHECK(aps::kFeaturedCount == 64);
    for (std::size_t i = 0; i < aps::kParamCount; ++i) {
        const auto& s = aps::kParams[i];
        CHECK(static_cast<std::size_t>(s.id) == i);
        CHECK(aps::kParamHelp[i].key == s.key);
        CHECK(!aps::kParamHelp[i].text.empty());
        CHECK(aps::kParamHelp[i].text.size() <= 120u);
        CHECK(aps::findParam(s.key) == s.id);

        const float norm = aps::toNormalized(s, s.def);
        CHECK(norm >= 0.0f);
        CHECK(norm <= 1.0f);
        const float back = aps::fromNormalized(s, norm);
        CHECK(back == Catch::Approx(s.def).margin(1.0e-3f * (s.max - s.min) + 1.0e-4f));

        const std::string formatted = aps::formatValue(s, s.def);
        const auto parsed = aps::parseValue(s, formatted);
        REQUIRE(parsed.has_value());
        CHECK(*parsed == Catch::Approx(s.def).margin(0.02f * (s.max - s.min) + 1.0e-2f));
    }
}

TEST_CASE("Apside preset serialization round-trips parameters, routes, curves, and macro names", "[core]") {
    aps::Preset p;
    p.name = "Periapsis Test";
    p.category = "Bass";
    p.params[aps::ParamId::oscSpecies] = 3.0f;
    p.params[aps::ParamId::pinch] = 0.72f;
    p.params[aps::ParamId::bifurcate] = 0.48f;
    p.params[aps::ParamId::jawariPress] = 0.66f;
    p.params[aps::ParamId::jawariHz] = 440.0f;
    p.macroNames = {"Snarl", "Split", "Drift", "Press", "Slope", "Chatter", "Sculpt", "Space"};
    p.routes[0] = aps::ModRoute{.source = aps::ModSource::macro1,
                                .dest = *aps::findModDest("pinch"),
                                .amount = 0.55f,
                                .via = aps::ModSource::off};
    p.routes[1] = aps::ModRoute{.source = aps::ModSource::mod1,
                                .dest = *aps::findModDest("jawariPress"),
                                .amount = -0.35f,
                                .via = aps::ModSource::macro4};

    const std::string json = aps::serializePreset(p);
    std::string err;
    const auto parsed = aps::parsePreset(json, &err);
    INFO("parse error: " << err);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == p.name);
    CHECK(parsed->category == p.category);
    CHECK(parsed->params[aps::ParamId::oscSpecies] == Catch::Approx(3.0f));
    CHECK(parsed->params[aps::ParamId::pinch] == Catch::Approx(0.72f).margin(1.0e-3f));
    CHECK(parsed->params[aps::ParamId::jawariHz] == Catch::Approx(440.0f).margin(0.5f));
    CHECK(parsed->macroNames == p.macroNames);
    CHECK(parsed->routes[0].source == aps::ModSource::macro1);
    CHECK(parsed->routes[0].amount == Catch::Approx(0.55f).margin(1.0e-3f));
    CHECK(parsed->routes[1].via == aps::ModSource::macro4);
}
