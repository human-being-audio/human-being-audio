// SPDX-License-Identifier: GPL-3.0-or-later
#include "lc/modulation.h"
#include "lc/modulators.h"
#include "lc/params.h"
#include "lc/preset.h"

#include <hba/core/preset_json.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {
// Every parameter away from its default, inside its range: a third of the way along, or the next choice.
lc::Params unusualParams() {
    auto p = lc::Params::defaults();
    for (const auto& s : lc::kParamSpecs) {
        if (s.kind == lc::ParamKind::continuous)
            p.set(s.id, s.min + (s.max - s.min) * 0.3137f);
        else
            p.set(s.id, s.def >= s.max ? s.min : s.def + 1.0f);
    }
    return p;
}
} // namespace

TEST_CASE("A preset round-trips every parameter, route, map, curve and macro name exactly", "[core][preset]") {
    lc::PresetData p;
    p.name = "Amen \xc3\xa9"
             "dit";
    p.category = "Jungle";
    p.params = unusualParams();
    p.params.set(lc::modParam(0, lc::ModField::shape), static_cast<float>(lc::ModShape::custom));
    p.params.set(lc::modParam(1, lc::ModField::shape), static_cast<float>(lc::ModShape::custom));
    p.curves[0] = hba::dsp::curves::make({{0.0f, -1.0f, -0.35f, hba::dsp::Segment::smooth},
                                          {0.33f, -0.30f, 0.0f, hba::dsp::Segment::line},
                                          {0.96f, 1.0f, 0.0f, hba::dsp::Segment::hold}});
    p.curves[1] = hba::dsp::curves::square();
    p.routes = {};
    p.routes[0] = lc::makeRoute(lc::ModSource::mod1, lc::ParamId::stutter, -0.4f);
    p.routes[1] = lc::makeRoute(lc::ModSource::macro3, lc::ParamId::filterCutoff, 0.7f,
                                hba::dsp::maps::make({{0.0f, -0.2f, 0.3f, hba::dsp::Segment::line},
                                                      {0.6f, 0.8f, 0.0f, hba::dsp::Segment::smooth},
                                                      {1.0f, 1.0f, 0.0f, hba::dsp::Segment::hold}}));
    p.routes[5] = lc::makeRoute(lc::ModSource::phrase, lc::ParamId::warpEven, 0.33f);
    p.routes[15] = lc::makeRoute(lc::ModSource::random, lc::ParamId::mix, -1.0f);
    p.macroNames = {"Chop", "Roll", "Dark", "", "Grit", "Tape", "Ring", "Wide"};

    const auto dumped = lc::serialisePresetJson(p);
    const auto json = hba::core::Json::parse(dumped);
    CHECK(json["format"] == "livecut-redux-preset");
    CHECK(json["version"] == lc::kPresetVersion);
    // Choices by name, toggles as true/false.
    CHECK(json["params"]["procedure"] == std::string(lc::choices::procedure[1]));
    CHECK(json["params"]["filterType"].is_string());
    CHECK(json["params"]["limiter"].is_boolean());
    CHECK(json["modMatrix"].size() == 4);
    CHECK(json["modMatrix"][1].contains("map"));
    CHECK(!json["modMatrix"][0].contains("map"));
    CHECK(json.contains("mod1Curve"));

    std::string error;
    const auto loaded = lc::parsePresetJson(dumped, &error);
    REQUIRE(loaded.has_value());
    CHECK(error.empty());
    CHECK(loaded->name == p.name);
    CHECK(loaded->category == "Jungle");
    for (const auto& s : lc::kParamSpecs) {
        INFO(s.key);
        if (lc::presetCarries(s.id))
            CHECK(loaded->params[s.id] == p.params[s.id]);
        else
            CHECK(loaded->params[s.id] == s.def);
    }
    // A preset lists the active routes in slot order (a session keeps every slot where it was).
    lc::ModRoutes packed{};
    for (std::size_t from = 0, to = 0; from < p.routes.size(); ++from)
        if (p.routes[from].active())
            packed[to++] = p.routes[from];
    CHECK(loaded->routes == packed);
    CHECK(loaded->curves == p.curves);
    CHECK(loaded->macroNames == p.macroNames);
    // Written again, it reads the same text.
    CHECK(lc::serialisePresetJson(*loaded) == dumped);
    CHECK(lc::parseRoutes(lc::serialiseRoutes(p.routes)) == p.routes);
}

TEST_CASE("A preset carries no performance: Cut and Latch stay with the player", "[core][preset]") {
    CHECK(!lc::presetCarries(lc::ParamId::held));
    CHECK(!lc::presetCarries(lc::ParamId::latch));
    CHECK(lc::presetCarries(lc::ParamId::macro1));
    lc::PresetData p;
    p.params.set(lc::ParamId::held, 1.0f);
    p.params.set(lc::ParamId::latch, 1.0f);
    const auto json = hba::core::Json::parse(lc::serialisePresetJson(p));
    CHECK(!json["params"].contains("held"));
    CHECK(!json["params"].contains("latch"));
    // One written by hand with them is read without them.
    const auto loaded = lc::parsePresetJson(
        R"({"format": "livecut-redux-preset", "version": 3, "params": {"held": true, "latch": true, "seed": 7}})");
    REQUIRE(loaded.has_value());
    CHECK(!loaded->params.flag(lc::ParamId::held));
    CHECK(!loaded->params.flag(lc::ParamId::latch));
    CHECK(loaded->params.whole(lc::ParamId::seed) == 7);
}

TEST_CASE("A preset leaves out a modulator's curve unless its shape is Custom, and takes defaults for what it omits",
          "[core][preset]") {
    lc::PresetData p;
    const auto json = hba::core::Json::parse(lc::serialisePresetJson(p));
    CHECK(!json.contains("mod1Curve"));
    CHECK(!json.contains("mod2Curve"));
    CHECK(json["modMatrix"].empty());

    const auto sparse = lc::parsePresetJson(
        R"({"format": "livecut-redux-preset", "version": 3, "name": "Sparse", "params": {"grid": "16", "stutter": 0.25}})");
    REQUIRE(sparse.has_value());
    CHECK(sparse->category == "General");
    CHECK(sparse->params.choice(lc::ParamId::grid) == 3);
    CHECK(sparse->params[lc::ParamId::stutter] == 0.25f);
    auto expected = lc::Params::defaults();
    expected.set(lc::ParamId::grid, 3.0f);
    expected.set(lc::ParamId::stutter, 0.25f);
    CHECK(sparse->params == expected);
    CHECK(sparse->routes == lc::defaultRoutes());
    CHECK(sparse->curves == lc::defaultModCurves());
}

TEST_CASE("A preset with a bad value, route or curve is refused with a reason, and an old one is not misread",
          "[core][preset]") {
    // Every preset this version reads says what it is.
    const auto made = [](const std::string& body) {
        return R"({"format": "livecut-redux-preset", "version": 3)" + (body.empty() ? std::string() : ", " + body) +
               "}";
    };
    std::string error;
    CHECK(!lc::parsePresetJson("[1, 2]", &error).has_value());
    CHECK(!error.empty());
    error.clear();
    CHECK(!lc::parsePresetJson(made(R"("params": {"grid": "7"})"), &error).has_value());
    CHECK(error.find("grid") != std::string::npos);
    error.clear();
    CHECK(!lc::parsePresetJson(made(R"("modMatrix": [{"source": "Nope", "dest": "stutter", "amount": 1}])"), &error)
               .has_value());
    CHECK(error.find("route 1") != std::string::npos);
    error.clear();
    CHECK(!lc::parsePresetJson(made(R"("macroNames": [1, 2])"), &error).has_value());
    CHECK(!lc::parsePresetJson(made(R"("mod1Curve": "x")"), &error).has_value());
    // An older one is refused, not misread: a version 2, a float version, no format, and 2.1's own flat files (no
    // format, no version, its own keys and units: Swing 54 would read as the most swing there is).
    for (const char* old : {R"({"format": "livecut-redux-preset", "version": 2, "params": {"seed": 3}})",
                            R"({"format": "livecut-redux-preset", "version": 3.0, "params": {"seed": 3}})",
                            R"({"version": 3, "params": {"seed": 3}})",
                            R"({"name": "Amen 172 Chopper", "category": "Jungle", "surface": "Classic",
                                "procedure": "CutProc11", "subdivision": "16", "swing": 54.0, "seed": 4})"}) {
        INFO(old);
        error.clear();
        CHECK(!lc::parsePresetJson(old, &error).has_value());
        CHECK(error.find("2.1") != std::string::npos);
    }
    // Out-of-range numbers are held to the range; whole numbers are rounded.
    const auto clamped = lc::parsePresetJson(made(R"("params": {"fade": 500, "climb": 6.6})"));
    REQUIRE(clamped.has_value());
    CHECK(clamped->params[lc::ParamId::fade] == 100.0f);
    CHECK(clamped->params[lc::ParamId::climb] == 7.0f);
}

TEST_CASE("Session state round-trips every matrix slot, the macro names and both curves", "[core][preset]") {
    lc::ModRoutes routes{};
    routes[3] = lc::makeRoute(lc::ModSource::slide, lc::ParamId::shiftHz, 0.5f);
    routes[9] = lc::makeRoute(lc::ModSource::macro8, lc::ParamId::rollPitch, -0.25f,
                              hba::dsp::maps::make({{0.0f, 1.0f}, {1.0f, -1.0f}}));
    CHECK(lc::parseRoutes(lc::serialiseRoutes(routes)) == routes);
    CHECK(lc::parseRoutes("not json") == lc::defaultRoutes());
    // A slot a newer build wrote that this one can't read is left empty, not the whole list.
    const auto partial = lc::parseRoutes(R"([{"source": "Mod 1", "dest": "stutter", "amount": 0.5},
                                             {"source": "Mod 9", "dest": "stutter", "amount": 0.5}])");
    CHECK(partial[0] == lc::makeRoute(lc::ModSource::mod1, lc::ParamId::stutter, 0.5f));
    CHECK(!partial[1].active());

    const lc::MacroNames names{"A", "B", "C", "D", "E", "F", "G", "H"};
    CHECK(lc::parseMacroNames(lc::serialiseMacroNames(names)) == names);
    CHECK(!lc::parseMacroNames("{").has_value());

    lc::ModCurves curves{hba::dsp::curves::sine(), hba::dsp::curves::rampDown()};
    CHECK(lc::parseModCurves(lc::serialiseModCurves(curves)) == curves);
    CHECK(lc::modCurveKey(0) == "mod1Curve");
    CHECK(lc::modCurveKey(1) == "mod2Curve");
}
