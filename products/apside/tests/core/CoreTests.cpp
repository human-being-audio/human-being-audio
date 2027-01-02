// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "aps/filter_law.h"
#include "aps/modulation.h"
#include "aps/param_help.h"
#include "aps/params.h"
#include "aps/preset.h"

#include <hba/core/preset_json.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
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

TEST_CASE("Every factory preset's parameter choices, routes, and custom curves parse without silent drops", "[core]") {
    const std::filesystem::path presetDir{APS_PRESET_DIR};
    REQUIRE(std::filesystem::is_directory(presetDir));
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(presetDir)) {
        if (entry.path().extension() != ".json")
            continue;
        ++count;
        const std::string name = entry.path().filename().string();
        std::ifstream in(entry.path());
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string raw = ss.str();

        const auto doc = nlohmann::json::parse(raw);
        INFO("preset: " << name);
        REQUIRE(doc.contains("params"));
        for (const auto& [key, val] : doc.at("params").items()) {
            INFO("param key: " << key);
            const auto id = aps::findParam(key);
            REQUIRE(id.has_value());
            const auto& spec = aps::spec(*id);
            if (val.is_string()) {
                const auto parsedVal = aps::parseValue(spec, val.get<std::string>());
                INFO("invalid choice string '" << val.get<std::string>() << "' for " << key
                                               << " (for dotted/triplet rates, set modNRate + modNFeel separately)");
                REQUIRE(parsedVal.has_value());
            }
        }

        if (doc.contains("modMatrix")) {
            for (const auto& r : doc.at("modMatrix")) {
                INFO("route: " << r.dump());
                REQUIRE(aps::findModSource(r.at("source").get<std::string>()).has_value());
                REQUIRE(aps::findModDest(r.at("dest").get<std::string>()).has_value());
                if (r.contains("via") && !r.at("via").get<std::string>().empty())
                    REQUIRE(aps::findModSource(r.at("via").get<std::string>()).has_value());
            }
        }

        std::string err;
        const auto preset = aps::parsePreset(raw, &err);
        INFO("parsePreset error: " << err);
        REQUIRE(preset.has_value());

        if (doc.contains("curves")) {
            REQUIRE(doc.at("curves").is_object());
            for (const auto& [cKey, cVal] : doc.at("curves").items()) {
                int lane = -1;
                for (int i = 0; i < aps::kModCount; ++i)
                    if (cKey == hba::core::curveKey(i))
                        lane = i;
                INFO("invalid curve key '" << cKey << "': use lane1Curve..lane4Curve");
                REQUIRE(lane >= 0);
                REQUIRE(cVal.is_array());
                for (const auto& pt : cVal) {
                    REQUIRE(pt.is_array());
                    REQUIRE(pt.size() >= 4u);
                    const std::string seg = pt.at(3).get<std::string>();
                    INFO("invalid curve segment '" << seg << "': use 'line', 'smooth', or 'hold'");
                    REQUIRE((seg == "line" || seg == "smooth" || seg == "hold"));
                }
                CHECK(preset->curves[static_cast<std::size_t>(lane)].count == static_cast<int>(cVal.size()));
            }
        }
    }
    CHECK(count == 75);
}
