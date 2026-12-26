// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/dsp_law.h"
#include "ln/modulation.h"
#include "ln/modulators.h"
#include "ln/params.h"
#include "ln/preset.h"
#include "ln/renamed.h"

#include <hba/core/test/renamed.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

TEST_CASE("Subprint 2.0 parameter table maps, clamps, formats, and parses cleanly", "[core]") {
    for (int i = 0; i < ln::kParamCount; ++i) {
        const auto id = static_cast<ln::ParamId>(i);
        const auto& s = ln::spec(id);
        REQUIRE(ln::findParam(s.key) == id);
        const float norm = ln::toNormalised(s, s.def);
        REQUIRE(norm >= 0.0f);
        REQUIRE(norm <= 1.0f);
        const float back = ln::fromNormalised(s, norm);
        REQUIRE(back == Catch::Approx(s.def).margin(1e-3f));
        const std::string formatted = ln::formatValue(s, s.def);
        REQUIRE(!formatted.empty());
        const auto parsed = ln::parseValueText(s, formatted);
        REQUIRE(parsed.has_value());
        if (s.kind == ln::ParamKind::continuous && s.unit != ln::Unit::speed)
            CHECK(*parsed == Catch::Approx(s.def).margin(std::max(0.05f, (s.max - s.min) * 0.015f)));
    }
    CHECK(ln::formatValue(ln::spec(ln::ParamId::filt1Hz), 1850.0f) == "1.85 kHz");
    CHECK(ln::formatValue(ln::spec(ln::ParamId::subSplit), 105.0f) == "105 Hz");
    CHECK(ln::formatValue(ln::spec(ln::ParamId::mod1Hz), 0.50f) == "0.50 Hz");
    CHECK(ln::parseValueText(ln::spec(ln::ParamId::filt1Hz), "2.4k").value() == Catch::Approx(2400.0f));
    CHECK(ln::parseValueText(ln::spec(ln::ParamId::attack), "0.25 s").value() == Catch::Approx(250.0f));
    CHECK(ln::parseValueText(ln::spec(ln::ParamId::mod1Speed), "x2").value() == Catch::Approx(2.0f));
    CHECK(ln::formatValue(ln::spec(ln::ParamId::grainOverlap), 2.0f) == "2.00\xc3\x97");
    CHECK(ln::formatValue(ln::spec(ln::ParamId::grainOverlap), 0.25f) == "0.25\xc3\x97");
    CHECK(ln::formatValue(ln::spec(ln::ParamId::grainStretch), 0.0f) == "+0.00\xc3\x97");
    CHECK(ln::formatValue(ln::spec(ln::ParamId::grainStretch), -0.5f) == "-0.50\xc3\x97");
    CHECK(ln::parseValueText(ln::spec(ln::ParamId::grainStretch), "freeze").value() == Catch::Approx(0.0f));
    CHECK(ln::parseValueText(ln::spec(ln::ParamId::grainStretch), "+1.25x").value() == Catch::Approx(1.25f));
    CHECK(ln::parseValueText(ln::spec(ln::ParamId::grainOverlap), "4x").value() == Catch::Approx(4.0f));
    const auto parsedDiv = ln::parseValueText(ln::spec(ln::ParamId::grainLen), "1/16");
    REQUIRE(parsedDiv.has_value());
    CHECK(*parsedDiv > 50.0f);
    CHECK(*parsedDiv < 120.0f);
}

TEST_CASE("Subprint 2.0 preset JSON round-trips params, matrix, MapCurves, curves, macroNames, and Strata meta",
          "[core]") {
    ln::Preset p;
    p.name = "Molten Strata";
    p.category = "Strata";
    p.autoPrint = true;
    p.printRoot = 31; // G1
    p.printStacks = 1;
    p.params[ln::ParamId::coreMode] = static_cast<float>(ln::CoreMode::virusGrain);
    p.params[ln::ParamId::genMix] = 0.72f;
    p.params[ln::ParamId::strataRoute] = static_cast<float>(ln::StrataRoute::resculpt);
    p.params[ln::ParamId::grainLen] = 42.0f;
    p.params[ln::ParamId::grainOverlap] = 3.5f;
    p.params[ln::ParamId::grainStretch] = -0.75f;
    p.params[ln::ParamId::grainShape] = 0.15f;
    p.params[ln::ParamId::grainSpray] = 0.40f;
    p.params[ln::ParamId::grainReverse] = 0.50f;
    p.params[ln::ParamId::grainSpread] = 0.85f;
    p.params[ln::ParamId::grainSync] = 1.0f;
    p.params[ln::ParamId::mod1Mode] = static_cast<float>(ln::ModMode::freeRun);
    p.params[ln::ParamId::mod1Hz] = 0.65f;
    p.params[ln::ParamId::mod1Shape] = static_cast<float>(ln::ModShape::custom);
    p.curves[0] = ln::curves::triangle();
    p.macroNames = {"Sweep", "Bite", "Grain", "Notch", "Speed", "Smear", "Sub", "Wide"};
    p.routes[0] = {ln::ModSource::macro1, *ln::modDestFor(ln::ParamId::filt1Hz), 0.75f,
                   ln::maps::make({{0.0f, 0.0f}, {0.5f, 0.25f}, {1.0f, 1.0f}})};

    const auto text = ln::serialisePreset(p);
    std::string err;
    const auto loaded = ln::parsePreset(text, &err);
    INFO("parse error: " << err);
    REQUIRE(loaded.has_value());
    CHECK(loaded->name == "Molten Strata");
    CHECK(loaded->autoPrint);
    CHECK(loaded->printRoot == 31);
    CHECK(loaded->printStacks == 1);
    CHECK(loaded->params.choice(ln::ParamId::coreMode) == static_cast<int>(ln::CoreMode::virusGrain));
    CHECK(loaded->params.choice(ln::ParamId::strataRoute) == static_cast<int>(ln::StrataRoute::resculpt));
    CHECK(loaded->params[ln::ParamId::genMix] == Catch::Approx(0.72f).margin(1e-4f));
    CHECK(loaded->params[ln::ParamId::grainLen] == Catch::Approx(42.0f).margin(1e-3f));
    CHECK(loaded->params[ln::ParamId::grainOverlap] == Catch::Approx(3.5f).margin(1e-3f));
    CHECK(loaded->params[ln::ParamId::grainStretch] == Catch::Approx(-0.75f).margin(1e-3f));
    CHECK(loaded->params[ln::ParamId::grainShape] == Catch::Approx(0.15f).margin(1e-3f));
    CHECK(loaded->params[ln::ParamId::grainSpray] == Catch::Approx(0.40f).margin(1e-3f));
    CHECK(loaded->params[ln::ParamId::grainReverse] == Catch::Approx(0.50f).margin(1e-3f));
    CHECK(loaded->params[ln::ParamId::grainSpread] == Catch::Approx(0.85f).margin(1e-3f));
    CHECK(loaded->params.on(ln::ParamId::grainSync));
    CHECK(loaded->params[ln::ParamId::mod1Hz] == Catch::Approx(0.65f).margin(1e-4f));
    CHECK(loaded->curves[0] == p.curves[0]);
    CHECK(loaded->macroNames == p.macroNames);
    CHECK(loaded->routes[0].source == ln::ModSource::macro1);
    CHECK(loaded->routes[0].amount == Catch::Approx(0.75f));
    CHECK(!loaded->routes[0].map.empty());
}

TEST_CASE("A preset keeps each print's own sound, and its recipes come out in the order they are made",
          "[core][preset]") {
    ln::Preset preset;
    preset.name = "Two Prints";
    preset.category = "Strata";
    preset.printRoot = 31;
    preset.params[ln::ParamId::genMix] = 0.8f;
    preset.printStacks = 1;
    const auto text = ln::serialisePreset(preset);
    CHECK(text.find("\"prints\"") == std::string::npos);
    const auto implied = ln::printRecipes(*ln::parsePreset(text), 44100.0, 120.0);
    REQUIRE(implied.size() == 2);
    CHECK(implied[0] == implied[1]);
    CHECK(implied[0].params == preset.params);
    CHECK(implied[0].root == 31);
    CHECK(implied[0].bpm == 120.0);
    CHECK(implied[0].sampleRate == 44100.0);

    ln::Patch first = preset, second = preset;
    first.params[ln::ParamId::detune] = 41.3f;
    first.params[ln::ParamId::mod2Shape] = static_cast<float>(ln::ModShape::custom);
    first.curves[1] = ln::curves::triangle();
    first.macroNames[0] = "Growl";
    second.routes[3] = {ln::ModSource::mod2, *ln::modDestFor(ln::ParamId::drive), 0.37f,
                        ln::maps::make({{0.0f, 0.0f}, {0.5f, 0.25f}, {1.0f, 1.0f}})};
    preset.prints = {first, second};
    const auto loaded = ln::parsePreset(ln::serialisePreset(preset));
    REQUIRE(loaded);
    REQUIRE(loaded->prints.size() == 2);
    CHECK(loaded->prints[0] == first);
    CHECK(loaded->prints[1] == second);
    const auto recipes = ln::printRecipes(*loaded, 48000.0, 172.0);
    REQUIRE(recipes.size() == 2);
    CHECK(static_cast<const ln::Patch&>(recipes[0]) == first);
    CHECK(static_cast<const ln::Patch&>(recipes[1]) == second);
    CHECK(recipes[1].root == 31);
    CHECK(ln::parsePatch(ln::serialisePatch(first)) == first);

    CHECK(ln::printRecipes(ln::Preset{}, 48000.0, 172.0).empty());
    for (const char* bad : {R"({"prints": 3})", R"({"prints": [7]})", R"({"prints": [{"noSuchParameter": 1}]})"})
        CHECK_FALSE(ln::parsePreset(bad));
    CHECK_FALSE(ln::parsePatch("not json"));
}

TEST_CASE("Only what a print can hear makes it a different print", "[core][strata]") {
    using Id = ln::ParamId;
    const ln::PrintRecipe recipe;
    const auto alikeWith = [&](Id id, float value, ln::PrintKind kind) {
        auto edited = recipe;
        edited.params[id] = value;
        REQUIRE(edited != recipe);
        return ln::printsAlike(recipe, edited, kind);
    };
    for (const auto kind : {ln::PrintKind::first, ln::PrintKind::stacked}) {
        CHECK(alikeWith(Id::subLevel, 0.11f, kind));
        CHECK(alikeWith(Id::outputGain, -7.0f, kind));
        CHECK(alikeWith(Id::genMix, 0.77f, kind));
        CHECK(alikeWith(Id::attack, 211.0f, kind));
        CHECK_FALSE(alikeWith(Id::tone, 0.9f, kind)); // the oscillators' tone, and Filter 1's slope
        CHECK_FALSE(alikeWith(Id::printBars, 2.0f, kind));
        CHECK_FALSE(alikeWith(Id::macro1, 0.5f, kind));
    }
    // The first print records the oscillators, and a print over another records what the Strata reads of it.
    CHECK_FALSE(alikeWith(Id::detune, 47.0f, ln::PrintKind::first));
    CHECK(alikeWith(Id::detune, 47.0f, ln::PrintKind::stacked));
    CHECK(alikeWith(Id::strataPos, 0.3f, ln::PrintKind::first));
    CHECK_FALSE(alikeWith(Id::strataPos, 0.3f, ln::PrintKind::stacked));

    auto named = recipe;
    named.macroNames[0] = "Growl";
    CHECK(ln::printsAlike(recipe, named, ln::PrintKind::first));
    auto routed = recipe;
    routed.routes[30] = {ln::ModSource::mod2, *ln::modDestFor(Id::subLevel), 0.4f, {}};
    CHECK(ln::printsAlike(recipe, routed, ln::PrintKind::first));
    routed.routes[30].dest = *ln::modDestFor(Id::drive);
    CHECK_FALSE(ln::printsAlike(recipe, routed, ln::PrintKind::first));
    auto faster = recipe;
    faster.bpm = 174.0;
    CHECK_FALSE(ln::printsAlike(recipe, faster, ln::PrintKind::first));
}

TEST_CASE("A print is as long as its bars at any tempo a host sends", "[core][strata]") {
    ln::PrintRecipe recipe;
    recipe.params[ln::ParamId::printBars] = 0.0f; // 1 bar
    for (const double bpm : {20.0, 35.0, 40.0, 172.0, 300.0, 350.0, 400.0}) {
        recipe.bpm = bpm;
        const auto length = ln::printLength(recipe);
        CAPTURE(bpm);
        CHECK(length.bpm == bpm);
        CHECK(length.samples == static_cast<int>(std::lround(240.0 / bpm * recipe.sampleRate)));
    }
}

TEST_CASE("Subprint 2.0 shared motion timing resolves Free-Hz followers, feel, stepped Speed, and swing", "[core]") {
    auto p = ln::Params::defaults();
    p[ln::ParamId::mod1Mode] = static_cast<float>(ln::ModMode::freeRun);
    p[ln::ParamId::mod1Hz] = 0.80f;
    p[ln::ParamId::mod1Speed] = 1.95f; // snaps to x2
    p[ln::ParamId::mod2Follow] = 1.0f; // Follow Mod 1
    p[ln::ParamId::mod2Ratio] = 4.0f;  // x2
    p[ln::ParamId::mod2Mode] = static_cast<float>(ln::ModMode::sync);

    CHECK(hba::dsp::laneModeIsFree(hba::dsp::resolveLaneMode(ln::modConfigs(p), 0)));
    CHECK(hba::dsp::laneModeIsFree(hba::dsp::resolveLaneMode(ln::modConfigs(p), 1)));
    CHECK(hba::dsp::resolveLaneRateHz(ln::modConfigs(p), 0) == Catch::Approx(1.60).margin(1e-6));
    CHECK(hba::dsp::resolveLaneRateHz(ln::modConfigs(p), 1) == Catch::Approx(3.20).margin(1e-6));

    // Musical time: dotted 1 bar (4 * 1.5 = 6 quarters) at speed x1.5 -> 4 quarters
    p[ln::ParamId::mod3Mode] = static_cast<float>(ln::ModMode::sync);
    p[ln::ParamId::mod3Rate] = 5.0f;  // "1 bar" = 4 quarters
    p[ln::ParamId::mod3Feel] = 1.0f;  // Dotted = x1.5
    p[ln::ParamId::mod3Speed] = 1.5f; // x1.5
    CHECK(hba::dsp::resolveLaneLengthQuarters(ln::modConfigs(p), 2) == Catch::Approx(4.0).margin(1e-6));

    // Swing delays every second sixteenth (e.g. ppq = 0.25) relative to straight (0.50)
    p[ln::ParamId::mod3Feel] = 0.0f;
    p[ln::ParamId::mod3Speed] = 1.0f;
    p[ln::ParamId::mod3Swing] = 0.50f;
    const double straightPhase = ln::modPhase(p, 2, {0.25, 0.25, 0.0, 0.0});
    p[ln::ParamId::mod3Swing] = 0.65f;
    const double swungPhase = ln::modPhase(p, 2, {0.25, 0.25, 0.0, 0.0});
    CHECK(swungPhase < straightPhase - 0.005);
}

TEST_CASE("Subprint 2.0 modulation matrix applies octaves, linear, wrap, and MapCurves deterministically", "[core]") {
    auto p = ln::Params::defaults();
    p[ln::ParamId::filt1Hz] = 500.0f;
    p[ln::ParamId::subPhase] = 300.0f;
    p[ln::ParamId::drive] = 0.20f;
    p[ln::ParamId::asym] = 0.0f;
    p[ln::ParamId::macro1] = 0.5f;

    ln::ModRoutes routes{};
    routes[0] = {ln::ModSource::macro1, *ln::modDestFor(ln::ParamId::filt1Hz), 1.0f}; // +1.5 oct at macro=0.5 (reach=3)
    routes[1] = {ln::ModSource::macro1, *ln::modDestFor(ln::ParamId::subPhase), 1.0f}; // +90 deg -> wraps to 30 deg
    routes[2] = {ln::ModSource::macro1, *ln::modDestFor(ln::ParamId::drive), 0.6f};    // linear: +0.5*0.6*0.70 -> 0.41
    routes[3] = {ln::ModSource::macro1, *ln::modDestFor(ln::ParamId::asym), 1.0f,
                 ln::maps::make({{0.0f, 0.0f}, {0.5f, 0.8f}, {1.0f, 1.0f}})}; // MapCurve: y(0.5)=0.8 * reach(1.0)

    const auto out = ln::modulated(p, routes, ln::restingSources(p));
    CHECK(out[ln::ParamId::filt1Hz] == Catch::Approx(500.0f * std::pow(2.0f, 1.5f)).margin(0.5f));
    CHECK(out[ln::ParamId::subPhase] == Catch::Approx(30.0f).margin(1e-3f));
    CHECK(out[ln::ParamId::drive] == Catch::Approx(0.41f).margin(1e-4f));
    CHECK(out[ln::ParamId::asym] == Catch::Approx(0.80f).margin(2e-2f));
}

TEST_CASE("Granular Freeze multiplier formatting avoids signed zero and parses UTF-8 times sign", "[core]") {
    const auto& stretch = ln::spec(ln::ParamId::grainStretch);
    const auto& overlap = ln::spec(ln::ParamId::grainOverlap);
    const auto& len = ln::spec(ln::ParamId::grainLen);

    // Freeze reads "+0.00×", never "-0.00×"; a stretch just off it shows its first digit rather than a zero.
    for (float zero : {-0.0f, 0.0f})
        CHECK(ln::formatValue(stretch, zero) == "+0.00\xc3\x97");
    CHECK(ln::formatValue(stretch, -0.005f) == "-0.005\xc3\x97");
    CHECK(ln::formatValue(stretch, 0.0049f) == "+0.005\xc3\x97");
    CHECK(ln::formatValue(stretch, 1.25f) == "+1.25\xc3\x97");
    CHECK(ln::formatValue(stretch, -0.50f) == "-0.50\xc3\x97");
    CHECK(ln::formatValue(overlap, 0.25f) == "0.25\xc3\x97");
    CHECK(ln::formatValue(overlap, 2.0f) == "2.00\xc3\x97");

    for (float v : {-2.0f, -0.5f, 0.0f, 0.75f, 2.0f}) {
        const auto parsed = ln::parseValueText(stretch, ln::formatValue(stretch, v));
        REQUIRE(parsed.has_value());
        CHECK(*parsed == Catch::Approx(v).margin(1e-2f));
    }
    for (float v : {0.25f, 0.5f, 2.0f, 8.0f}) {
        const auto parsed = ln::parseValueText(overlap, ln::formatValue(overlap, v));
        REQUIRE(parsed.has_value());
        CHECK(*parsed == Catch::Approx(v).margin(5e-2f));
    }
    CHECK(ln::parseValueText(stretch, "FREEZE") == Catch::Approx(0.0f));
    const auto parsedDiv = ln::parseValueText(len, "1/16T");
    REQUIRE(parsedDiv.has_value());
    CHECK(ln::law::grainSyncIndex(*parsedDiv) == 5);
}

TEST_CASE("A preset that names a renamed choice by its old label loads as by its new one", "[core][preset]") {
    for (const auto& renamed : ln::kRenamedLabels) {
        INFO(renamed.was);
        int choices = 0;
        for (std::size_t i = 0; i < ln::kParams.size(); ++i) {
            const auto& s = ln::kParams[i];
            const auto at = std::find(s.choices.begin(), s.choices.end(), renamed.is);
            if (at == s.choices.end())
                continue;
            INFO(s.key);
            ln::Preset preset;
            preset.name = "Renamed";
            preset.params.values[i] = static_cast<float>(at - s.choices.begin());
            const auto json = ln::serialisePreset(preset);
            auto old = hba::core::Json::parse(json);
            REQUIRE(hba::core::test::restoreOldLabel(old, s.key, renamed) == 1);
            const auto now = ln::parsePreset(json);
            const auto then = ln::parsePreset(old.dump());
            REQUIRE(now.has_value());
            REQUIRE(then.has_value());
            CHECK(now->params.values[i] == preset.params.values[i]);
            CHECK(then->params.values == now->params.values);
            ++choices;
        }
        CHECK(choices > 0);
    }
}
