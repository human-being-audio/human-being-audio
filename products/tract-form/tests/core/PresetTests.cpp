#include "tf/preset.h"
#include "tf/renamed.h"

#include <hba/core/test/renamed.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>

using Catch::Approx;
using namespace tf;

TEST_CASE("a preset survives a round trip") {
    Preset preset;
    preset.name = "Velvet Roller";
    preset.category = "Rollers";
    preset.params[ParamId::coupling] = 0.9f;
    preset.params[ParamId::tractMode] = 2.0f;
    preset.params[ParamId::limit] = 0.0f;
    preset.params[ParamId::aDetune] = -12.5f;

    const auto parsed = parsePreset(serialisePreset(preset));
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == "Velvet Roller");
    CHECK(parsed->category == "Rollers");
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        CAPTURE(kParams[i].key);
        CHECK(parsed->params.values[i] == Approx(preset.params.values[i]));
    }
}

TEST_CASE("missing keys take defaults") {
    const auto parsed = parsePreset(R"({"name":"Sparse","coupling":0.1,"tractMode":"Cavity","phaseReset":true})");
    REQUIRE(parsed.has_value());
    CHECK(parsed->params[ParamId::coupling] == Approx(0.1f));
    CHECK(parsed->params.choice(ParamId::tractMode) == 2);
    CHECK(parsed->params.on(ParamId::phaseReset));
    CHECK(parsed->params[ParamId::beat] == Approx(spec(ParamId::beat).def));
}

TEST_CASE("out-of-range numbers are clamped") {
    const auto parsed = parsePreset(R"({"coupling":7,"aDetune":-900})");
    REQUIRE(parsed.has_value());
    CHECK(parsed->params[ParamId::coupling] == Approx(1.0f));
    CHECK(parsed->params[ParamId::aDetune] == Approx(-50.0f));
}

TEST_CASE("bad presets are rejected with a reason") {
    std::string error;
    CHECK_FALSE(parsePreset("[1,2]", &error).has_value());
    CHECK(error == "preset is not a JSON object");
    CHECK_FALSE(parsePreset(R"({"wobble":1})", &error).has_value());
    CHECK(error == "unknown parameter \"wobble\"");
    CHECK_FALSE(parsePreset(R"({"tractMode":"x"})", &error).has_value());
    CHECK(error == "bad value for \"tractMode\"");
    CHECK_FALSE(parsePreset("not json", &error).has_value());
}

TEST_CASE("a drawn curve travels with a preset whose modulator plays it") {
    Preset preset;
    preset.name = "Drawn";
    preset.params[modParam(1, ModField::shape)] = static_cast<float>(ModShape::custom);
    preset.params[modParam(5, ModField::shape)] = static_cast<float>(ModShape::custom);
    preset.curves[1] = curves::make({ { 0.0f, -1.0f, 0.5f, Segment::line },
                                      { 0.25f, 0.5f, 0.0f, Segment::hold },
                                      { 0.6f, 1.0f, 0.0f, Segment::smooth } });
    preset.curves[5] = curves::make({{0.1f, 0.7f, 0.0f, Segment::hold}, {0.9f, -0.2f}});

    const auto json = serialisePreset(preset);
    CHECK(json.find("mod2Curve") != std::string::npos);
    CHECK(json.find("mod6Curve") != std::string::npos);
    CHECK(json.find("mod1Curve") == std::string::npos); // modulator 1 is not Custom

    const auto parsed = parsePreset(json);
    REQUIRE(parsed.has_value());
    CHECK(parsed->curves[1] == preset.curves[1]);
    CHECK(parsed->curves[5] == preset.curves[5]);
    CHECK(parsed->curves[0] == defaultModCurves()[0]);
}

TEST_CASE("a malformed curve is rejected with a reason") {
    std::string error;
    CHECK_FALSE(parsePreset(R"({"mod1Curve":[[0,0,0,"wavy"]]})", &error).has_value());
    CHECK(error == "bad value for \"mod1Curve\"");
    CHECK_FALSE(parsePreset(R"({"mod1Curve":[[0,0]]})", &error).has_value());
    CHECK_FALSE(parsePreset(R"({"mod1Curve":[]})", &error).has_value());
}

TEST_CASE("routes and macro names travel with a preset") {
    Preset preset;
    preset.name = "Routed";
    preset.routes = {};
    preset.routes[0] = {ModSource::mod6, *modDestFor(ParamId::subWarmth), -0.4f};
    preset.routes[1] = {ModSource::pressure, *modDestFor(ParamId::fit), 0.25f};
    preset.routes[2] = {ModSource::macro8, *modDestFor(ParamId::mod3Depth), 1.0f};
    preset.routes[5] = {ModSource::random, *modDestFor(ParamId::cutoff), 0.125f}; // slots are written in order
    preset.macroNames = {"One", "", "Three", "Four", "Five", "Six", "Seven", "Eight"};

    const auto json = serialisePreset(preset);
    CHECK(json.find("\"source\": \"Mod 6\"") != std::string::npos);
    CHECK(json.find("\"dest\": \"subWarmth\"") != std::string::npos);
    const auto parsed = parsePreset(json);
    REQUIRE(parsed.has_value());
    CHECK(parsed->macroNames == preset.macroNames);
    CHECK(parsed->routes[0] == preset.routes[0]);
    CHECK(parsed->routes[1] == preset.routes[1]);
    CHECK(parsed->routes[2] == preset.routes[2]);
    CHECK(parsed->routes[3] == preset.routes[5]);
    for (std::size_t slot = 4; slot < parsed->routes.size(); ++slot)
        CHECK_FALSE(parsed->routes[slot].active());

    // The session form of the matrix reads back the same.
    CHECK(parseRoutes(serialiseRoutes(parsed->routes)) == parsed->routes);
    CHECK(parseRoutes("not json") == ModRoutes{});
}

TEST_CASE("a preset without a matrix plays the default patch's routes; one with a matrix and no names is unnamed") {
    const auto bare = parsePreset(R"({"name":"Bare"})");
    REQUIRE(bare.has_value());
    CHECK(bare->routes == defaultRoutes());
    CHECK(bare->macroNames == defaultMacroNames());
    const auto own = parsePreset(R"({"modMatrix":[{"source":"Wheel","dest":"morphX","amount":0.5}]})");
    REQUIRE(own.has_value());
    CHECK(own->routes[0] == ModRoute{ModSource::wheel, *modDestFor(ParamId::morphX), 0.5f});
    CHECK_FALSE(own->routes[1].active());
    CHECK(own->macroNames == MacroNames{});
}

TEST_CASE("a bad route is rejected with a reason") {
    std::string error;
    CHECK_FALSE(parsePreset(R"({"modMatrix":[{"source":"Nose","dest":"morphX","amount":0.5}]})", &error).has_value());
    CHECK(error == "bad route 1 in \"modMatrix\"");
    // A choice is not a destination.
    CHECK_FALSE(
        parsePreset(R"({"modMatrix":[{"source":"Wheel","dest":"foldType","amount":0.5}]})", &error).has_value());
    CHECK_FALSE(parsePreset(R"({"macroNames":"Cutoff"})", &error).has_value());
    CHECK(error == "\"macroNames\" must be a list of up to eight names");
    // Amounts are clamped to -1..1.
    const auto loud = parsePreset(R"({"modMatrix":[{"source":"Wheel","dest":"morphX","amount":7}]})");
    REQUIRE(loud.has_value());
    CHECK(loud->routes[0].amount == 1.0f);
}

TEST_CASE("a route's map travels with a preset and the session; a route without one reads straight") {
    Preset preset;
    preset.routes = {};
    preset.routes[0] = {ModSource::macro1, *modDestFor(ParamId::morphX), 1.0f};
    preset.routes[0].map = maps::make({{0.5f, 0.0f}, {1.0f, 1.0f}});
    preset.routes[1] = {ModSource::mod2, *modDestFor(ParamId::width), -0.3f};
    preset.routes[1].map = maps::make({{0.0f, 1.0f, -0.4f, Segment::smooth},
                                       {0.37f, -0.25f, 0.6f, Segment::line},
                                       {0.5f, 0.0f, 0.0f, Segment::hold},
                                       {1.0f, 0.9f}});
    preset.routes[2] = {ModSource::wheel, *modDestFor(ParamId::drive), 0.5f}; // straight

    const auto json = serialisePreset(preset);
    CHECK(json.find("\"map\"") != std::string::npos);
    const auto parsed = parsePreset(json);
    REQUIRE(parsed.has_value());
    CHECK(parsed->routes[0] == preset.routes[0]);
    CHECK(parsed->routes[1] == preset.routes[1]);
    CHECK(parsed->routes[2] == preset.routes[2]);
    CHECK(parsed->routes[2].map.empty());
    CHECK(parseRoutes(serialiseRoutes(preset.routes)) == preset.routes);

    // An inactive slot keeps its map in the session (a route turned down to 0 and up again).
    ModRoutes session{};
    session[4] = {ModSource::macro3, *modDestFor(ParamId::cutoff), 0.0f};
    session[4].map = maps::make({{0.2f, 1.0f}, {0.8f, -1.0f}});
    CHECK(parseRoutes(serialiseRoutes(session)) == session);

    // Only routes that bend their source write a map: the default patch's write none.
    Preset plain;
    CHECK(serialisePreset(plain).find("\"map\"") == std::string::npos);
    CHECK(serialiseRoutes(defaultRoutes()).find("\"map\"") == std::string::npos);

    // Every route before maps, and an empty list, reads straight.
    const auto old = parsePreset(R"({"modMatrix":[{"source":"Macro 1","dest":"morphX","amount":0.5},
                                                  {"source":"Mod 1","dest":"cutoff","amount":0.5,"map":[]}]})");
    REQUIRE(old.has_value());
    CHECK(old->routes[0] == ModRoute{ModSource::macro1, *modDestFor(ParamId::morphX), 0.5f});
    CHECK(old->routes[0].map.empty());
    CHECK(old->routes[1].map.empty());
    const auto bent = parsePreset(R"({"modMatrix":[{"source":"Macro 1","dest":"morphX","amount":0.5,
                                                    "map":[[0.5, 0, 0, "line"], [1, 1, 0, "smooth"]]}]})");
    REQUIRE(bent.has_value());
    CHECK(bent->routes[0].map == maps::make({{0.5f, 0.0f}, {1.0f, 1.0f, 0.0f, Segment::smooth}}));
}

TEST_CASE("a bad map makes a bad route") {
    std::string error;
    CHECK_FALSE(
        parsePreset(R"({"modMatrix":[{"source":"Wheel","dest":"morphX","amount":0.5,"map":[[0.5, 2, 0, "warp"]]}]})",
                    &error)
            .has_value());
    CHECK(error == "bad route 1 in \"modMatrix\"");
    CHECK_FALSE(
        parsePreset(R"({"modMatrix":[{"source":"Wheel","dest":"morphX","amount":0.5,"map":"straight"}]})", &error)
            .has_value());
    // In the session a route whose response cannot be read keeps the route, straight (a newer build's
    // response never costs an older one the route), and the rest still read.
    const auto routes = parseRoutes(
        R"([{"source":"Wheel","dest":"morphX","amount":0.5,"map":7},{"source":"Wheel","dest":"drive","amount":0.25}])");
    CHECK(routes[0] == ModRoute{ModSource::wheel, *modDestFor(ParamId::morphX), 0.5f});
    CHECK(routes[1] == ModRoute{ModSource::wheel, *modDestFor(ParamId::drive), 0.25f});
}

TEST_CASE("a modulator's feel, speed and swing travel with a preset, after its loop") {
    Preset preset;
    preset.params[modParam(1, ModField::feel)] = static_cast<float>(hba::dsp::LaneFeel::triplet);
    preset.params[modParam(1, ModField::speed)] = 1.5f;
    preset.params[modParam(1, ModField::swing)] = 0.625f;
    preset.params[modParam(4, ModField::feel)] = static_cast<float>(hba::dsp::LaneFeel::dotted);
    preset.params[modParam(4, ModField::speed)] = 0.25f;
    const std::string json = serialisePreset(preset);
    const auto loop = json.find("\"mod2Loop\"");
    const auto feel = json.find("\"mod2Feel\": \"Triplet\"");
    const auto speed = json.find("\"mod2Speed\": 1.5");
    const auto swing = json.find("\"mod2Swing\": 0.625");
    REQUIRE(loop != std::string::npos);
    REQUIRE(feel != std::string::npos);
    REQUIRE(speed != std::string::npos);
    REQUIRE(swing != std::string::npos);
    CHECK((loop < feel && feel < speed && speed < swing));
    CHECK(swing < json.find("\"mod3On\""));
    CHECK(json.find("\"mod5Feel\": \"Dotted\"") != std::string::npos);
    CHECK(json.find("\"mod1Feel\": \"Straight\"") != std::string::npos);

    const auto parsed = parsePreset(json);
    REQUIRE(parsed.has_value());
    for (int mod = 0; mod < kModCount; ++mod)
        for (const ModField f : {ModField::rate, ModField::feel, ModField::speed, ModField::swing}) {
            CAPTURE(mod, static_cast<int>(f));
            CHECK(parsed->params[modParam(mod, f)] == preset.params[modParam(mod, f)]);
        }
    // The old triplet rates are not lengths any more: a preset that still has one is refused, not misread.
    std::string error;
    CHECK_FALSE(parsePreset(R"({"mod1Rate":"1/8T"})", &error).has_value());
    CHECK(error == "bad value for \"mod1Rate\"");
    const auto straight = parsePreset(R"({"mod1Rate":"1/8","mod1Feel":"Triplet"})");
    REQUIRE(straight.has_value());
    CHECK(modTime(straight->params, 0).quarters == Approx(1.0 / 3.0));
}

TEST_CASE("A preset that names a renamed choice by its old label loads as by its new one", "[core][preset]") {
    for (const auto& renamed : tf::kRenamedLabels) {
        INFO(renamed.was);
        int choices = 0;
        for (std::size_t i = 0; i < tf::kParams.size(); ++i) {
            const auto& s = tf::kParams[i];
            const auto at = std::find(s.choices.begin(), s.choices.end(), renamed.is);
            if (at == s.choices.end())
                continue;
            INFO(s.key);
            tf::Preset preset;
            preset.name = "Renamed";
            preset.params.values[i] = static_cast<float>(at - s.choices.begin());
            const auto json = tf::serialisePreset(preset);
            auto old = hba::core::Json::parse(json);
            REQUIRE(hba::core::test::restoreOldLabel(old, s.key, renamed) == 1);
            const auto now = tf::parsePreset(json);
            const auto then = tf::parsePreset(old.dump());
            REQUIRE(now.has_value());
            REQUIRE(then.has_value());
            CHECK(now->params.values[i] == preset.params.values[i]);
            CHECK(then->params.values == now->params.values);
            ++choices;
        }
        CHECK(choices > 0);
    }
}

TEST_CASE("A Tract Form 2.1.4 preset with retired reach/morph keys and renamed labels opens cleanly",
          "[core][preset]") {
    const std::string legacy = R"({
        "name": "Acid Snap 2.1.4",
        "category": "Pluck & Stab",
        "reach": 17.029,
        "morph": 0.4,
        "aModel": "PD",
        "bModel": "Sine",
        "foldType": "Buchla",
        "filterType": "MS-20",
        "modMatrix": [
            {"source": "Mod 1", "dest": "reach", "amount": 1.0},
            {"source": "Macro 3", "dest": "morph", "amount": 0.75},
            {"source": "Wheel", "dest": "drive", "amount": 0.5}
        ]
    })";
    std::string error;
    const auto parsed = tf::parsePreset(legacy, &error);
    INFO("error: " << error);
    REQUIRE(parsed.has_value());
    CHECK(parsed->params.choice(tf::ParamId::aModel) == static_cast<int>(tf::VoiceModel::pd));
    CHECK(parsed->params.choice(tf::ParamId::bModel) == static_cast<int>(tf::VoiceModel::sine));
    CHECK(parsed->params.choice(tf::ParamId::foldType) == static_cast<int>(tf::FoldType::buchla));
    CHECK(parsed->params.choice(tf::ParamId::filterType) == static_cast<int>(tf::FilterType::ms20));
    CHECK(parsed->params[tf::ParamId::morphX] == Approx(0.4f));
    // Retired `reach` route dropped cleanly; `morph` route migrated to `morphX`; `drive` preserved.
    REQUIRE(parsed->routes[0].active());
    CHECK(parsed->routes[0].source == tf::ModSource::macro3);
    CHECK(tf::modDestInfo(parsed->routes[0].dest).param == tf::ParamId::morphX);
    CHECK(parsed->routes[0].amount == Approx(0.75f));
    REQUIRE(parsed->routes[1].active());
    CHECK(parsed->routes[1].source == tf::ModSource::wheel);
    CHECK(tf::modDestInfo(parsed->routes[1].dest).param == tf::ParamId::drive);
    CHECK_FALSE(parsed->routes[2].active());
}
