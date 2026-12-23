// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cr/crest.h"
#include "cr/modulation.h"
#include "cr/params.h"
#include "cr/preset.h"
#include "cr/renamed.h"

#include <hba/core/preset_json.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

TEST_CASE("The featured banks start with the eight macros", "[core]") {
    CHECK(cr::kFeaturedCount <= 64);
    CHECK(cr::kFeaturedCount % 8 == 0);
    for (int i = 0; i < 8; ++i) {
        const auto& s = cr::kParams[static_cast<std::size_t>(i)];
        CHECK(s.id == cr::macroParam(i));
        CHECK(s.featured);
    }
    CHECK(!cr::presetCarries(cr::ParamId::mixLock));
    CHECK(!cr::presetCarries(cr::ParamId::delta));
    CHECK(!cr::presetCarries(cr::ParamId::latencyMode));
    CHECK(!cr::presetCarries(cr::ParamId::oversample));
    CHECK(cr::presetCarries(cr::ParamId::dispersion));
    CHECK(cr::presetCarries(cr::ParamId::ottDepth));
    CHECK(cr::presetCarries(cr::ParamId::clipDrive));
    CHECK(cr::presetCarries(cr::ParamId::ceiling));
}

TEST_CASE("Every parameter round-trips through normalisation and formatted text", "[core]") {
    for (const auto& s : cr::kParams) {
        for (float t : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
            const float real = cr::fromNormalised(s, t);
            const float back = cr::toNormalised(s, real);
            if (s.kind == cr::ParamKind::continuous) {
                CHECK(back == Catch::Approx(t).margin(1.0e-4f));
            }
            const std::string text = cr::formatValue(s, real);
            REQUIRE(!text.empty());
            const auto parsed = cr::parseValueText(s, text);
            INFO("param=" << s.key << " text=" << text);
            REQUIRE(parsed.has_value());
            CHECK(cr::formatValue(s, *parsed) == text);
        }
    }
    // Host-typed shorthand checks.
    CHECK(cr::parseValueText(cr::spec(cr::ParamId::highXover), "2.4k").value_or(0.0f) == Catch::Approx(2400.0f));
    CHECK(cr::parseValueText(cr::spec(cr::ParamId::ceiling), "-0.5db").value_or(0.0f) == Catch::Approx(-0.5f));
}

TEST_CASE("Presets round-trip through JSON with routes, via scaling, curves, and macro names", "[core]") {
    cr::Preset p{};
    p.name = "Empirical Master";
    p.category = "Master";
    p.params.set(cr::ParamId::dispersion, 0.65f);
    p.params.set(cr::ParamId::ottDepth, 0.35f);
    p.params.set(cr::ParamId::clipDrive, 6.0f);
    p.params.set(cr::ParamId::ceiling, -0.5f);
    p.params.set(cr::ParamId::mixLock, 1.0f);
    p.params.set(cr::ParamId::delta, 1.0f);
    p.routes = {};
    p.routes[0] = cr::makeRoute(cr::ModSource::mod1, cr::ParamId::clipDrive, 0.40f, {}, cr::ModSource::macro1);
    p.macroNames = {"Punch", "Glue", "Air", "Drive", "Mask", "Snap", "Tilt", "Mix"};

    const std::string json = cr::serialisePreset(p);
    std::string err;
    const auto parsed = cr::parsePreset(json, &err);
    INFO(err);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == p.name);
    CHECK(parsed->category == p.category);
    CHECK(parsed->params[cr::ParamId::dispersion] == Catch::Approx(0.65f));
    CHECK(parsed->params[cr::ParamId::ottDepth] == Catch::Approx(0.35f));
    CHECK(parsed->params[cr::ParamId::clipDrive] == Catch::Approx(6.0f));
    // Session-only toggles must not be carried by presets.
    CHECK(parsed->params[cr::ParamId::mixLock] == 0.0f);
    CHECK(parsed->params[cr::ParamId::delta] == 0.0f);
    CHECK(parsed->routes[0].via == cr::ModSource::macro1);
    CHECK(parsed->macroNames == p.macroNames);
}

TEST_CASE("A preset holds no Latency or Oversample, and an older file that does still loads", "[core][preset]") {
    cr::Preset p{};
    p.name = "Tracked";
    p.params.set(cr::ParamId::clipDrive, 6.0f);
    p.params.set(cr::ParamId::latencyMode, static_cast<float>(cr::LatencyMode::direct));
    p.params.set(cr::ParamId::oversample, static_cast<float>(cr::OversampleChoice::x1));
    auto json = hba::core::Json::parse(cr::serialisePreset(p));
    CHECK_FALSE(json["params"].contains("latencyMode"));
    CHECK_FALSE(json["params"].contains("oversample"));

    json["params"]["latencyMode"] = 0;
    json["params"]["oversample"] = 1;
    std::string error;
    const auto old = cr::parsePreset(json.dump(), &error);
    INFO(error);
    REQUIRE(old.has_value());
    CHECK(old->name == "Tracked");
    CHECK(old->params[cr::ParamId::clipDrive] == 6.0f);

    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(CR_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        INFO(entry.path().filename().string());
        std::ifstream in(entry.path());
        const auto factory = hba::core::Json::parse(in);
        CHECK_FALSE(factory["params"].contains("latencyMode"));
        CHECK_FALSE(factory["params"].contains("oversample"));
        ++files;
    }
    CHECK(files >= 34);
}

TEST_CASE("A preset saved with a retired parameter still loads, without it", "[core][preset]") {
    cr::Preset p{};
    p.name = "Linked";
    p.params.set(cr::ParamId::glide, 120.0f);
    auto json = hba::core::Json::parse(cr::serialisePreset(p));
    for (const auto key : cr::kRetiredParams)
        json["params"][std::string(key)] = "Peer 2";
    std::string error;
    const auto old = cr::parsePreset(json.dump(), &error);
    INFO(error);
    REQUIRE(old.has_value());
    CHECK(error.empty());
    CHECK(old->params.values == p.params.values);
    for (const auto key : cr::kRetiredParams)
        CHECK_FALSE(hba::core::Json::parse(cr::serialisePreset(*old))["params"].contains(std::string(key)));
}

TEST_CASE("Latency reads by the names its releases showed", "[core][preset]") {
    const auto& s = cr::spec(cr::ParamId::latencyMode);
    for (const auto& renamed : cr::kRenamedLabels) {
        INFO(renamed.was);
        const auto now = hba::core::readParamJson(s, hba::core::Json(renamed.is), cr::clampValue);
        REQUIRE(now.has_value());
        CHECK(hba::core::readParamJson(s, hba::core::Json(renamed.was), cr::clampValue, cr::kRenamedLabels) == now);
    }
}

TEST_CASE("Pitch bend source normalizes full +-2 semitone travel to +-1.0", "[core]") {
    CHECK(cr::bendSourceValue(0.0) == Catch::Approx(0.0));
    CHECK(cr::bendSourceValue(1.0) == Catch::Approx(0.5));
    CHECK(cr::bendSourceValue(-1.0) == Catch::Approx(-0.5));
    CHECK(cr::bendSourceValue(2.0) == Catch::Approx(1.0));
    CHECK(cr::bendSourceValue(-2.0) == Catch::Approx(-1.0));
    CHECK(cr::bendSourceValue(4.0) == Catch::Approx(1.0));
    CHECK(cr::bendSourceValue(-4.0) == Catch::Approx(-1.0));
}
