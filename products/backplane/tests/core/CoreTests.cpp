// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "bn/dsp_law.h"
#include "bn/lut_adaa.h"
#include "bn/modulation.h"
#include "bn/params.h"
#include "bn/preset.h"
#include "bn/renamed.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/core/test/renamed.h>

#include <algorithm>
#include <cmath>

using Catch::Approx;

TEST_CASE("Backplane parameter contract: 64 automatable params and macros in bank 1", "[core]") {
    int automatable = 0;
    for (std::size_t i = 0; i < bn::kParamCount; ++i) {
        const auto& s = bn::kParams[i];
        REQUIRE(!s.key.empty());
        REQUIRE(!s.name.empty());
        REQUIRE(s.min <= s.def);
        REQUIRE(s.def <= s.max);
        if (s.automatable)
            ++automatable;
        const auto found = bn::findParam(s.key);
        REQUIRE(found.has_value());
        REQUIRE(static_cast<std::size_t>(*found) == i);
    }
    REQUIRE(automatable == 64);
    for (int m = 0; m < bn::kMacroCount; ++m)
        REQUIRE(static_cast<int>(bn::macroParam(m)) == m);
}

TEST_CASE("Backplane value format and parse round-trip", "[core]") {
    for (std::size_t i = 0; i < bn::kParamCount; ++i) {
        const auto& s = bn::kParams[i];
        const float defVal = s.def;
        const std::string text = bn::formatValue(s, defVal);
        REQUIRE(!text.empty());
        const auto parsed = bn::parseValueText(s, text);
        REQUIRE(parsed.has_value());
        const float tol = s.kind == bn::ParamKind::continuous ? std::max(0.02f, 0.02f * (s.max - s.min)) : 0.01f;
        REQUIRE(std::abs(*parsed - defVal) <= tol);
    }
}

TEST_CASE("Drawable LUT-ADAA2 exact analytical antiderivatives across all presets", "[core]") {
    for (int p = 0; p < static_cast<int>(bn::LutShapePreset::count); ++p) {
        const auto curve = bn::lutPresetCurve(static_cast<bn::LutShapePreset>(p));
        bn::LutAdaa2Table table;
        table.build(curve);

        REQUIRE(std::abs(table.ad1(0.0)) < 1.0e-12);
        REQUIRE(std::abs(table.ad2(0.0)) < 1.0e-12);

        // Verify F1'(u) == f(u) and F2'(u) == F1(u) numerically inside every interior bin and beyond rails.
        const double h = 1.0e-6;
        for (int idx = 0; idx < 45; ++idx) {
            const double u = -1.8 + 3.6 * static_cast<double>(idx) / 44.0;
            // Avoid sampling straddling a grid knot by nudging to bin interior.
            const double df1 = (table.ad1(u + h) - table.ad1(u - h)) / (2.0 * h);
            const double df2 = (table.ad2(u + h) - table.ad2(u - h)) / (2.0 * h);
            REQUIRE(df1 == Approx(table.eval(u)).margin(5.0e-4));
            REQUIRE(df2 == Approx(table.ad1(u)).margin(5.0e-4));
        }
    }
}

TEST_CASE("Backplane preset JSON serialisation round-trips params, routes, MapCurve, and lutCurve", "[core]") {
    bn::Preset orig;
    orig.name = "STN Glass Lab";
    orig.category = "LUT Shaper Lab";
    orig.params[bn::ParamId::splitMode] = static_cast<float>(bn::SplitMode::threeBand);
    orig.params[bn::ParamId::laneAMod1] = static_cast<float>(bn::ModuleKind::rattleSav);
    orig.params[bn::ParamId::curveDrive] = 0.77f;
    orig.params[bn::ParamId::mod1Shape] = static_cast<float>(bn::ModShape::custom);
    orig.curves[0] = bn::curves::triangle();
    orig.lutCurve = bn::lutPresetCurve(bn::LutShapePreset::sineFold);
    orig.macroNames = {"Fold", "Rattle", "Bode", "Morph", "Split", "Wide", "Sweep", "Chaos"};
    orig.routes[0] = bn::ModRoute{bn::ModSource::envB, *bn::modDestFor(bn::ParamId::laneCAmt1), 0.65f,
                                  bn::maps::make({{0.0f, 0.0f}, {0.4f, 0.85f}, {1.0f, 1.0f}})};

    const std::string json = bn::serialisePreset(orig);
    std::string err;
    const auto parsed = bn::parsePreset(json, &err);
    INFO("parse error: " << err);
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->name == orig.name);
    REQUIRE(parsed->category == orig.category);
    REQUIRE(parsed->params[bn::ParamId::splitMode] == Approx(orig.params[bn::ParamId::splitMode]));
    REQUIRE(parsed->params[bn::ParamId::laneAMod1] == Approx(orig.params[bn::ParamId::laneAMod1]));
    REQUIRE(parsed->params[bn::ParamId::curveDrive] == Approx(orig.params[bn::ParamId::curveDrive]).margin(1e-4f));
    REQUIRE(parsed->lutCurve == orig.lutCurve);
    REQUIRE(parsed->curves[0] == orig.curves[0]);
    REQUIRE(parsed->macroNames == orig.macroNames);
    REQUIRE(parsed->routes[0] == orig.routes[0]);
}

TEST_CASE("A preset that names a renamed choice by its old label loads as by its new one", "[core][preset]") {
    for (const auto& renamed : bn::kRenamedLabels) {
        INFO(renamed.was);
        int choices = 0;
        for (std::size_t i = 0; i < bn::kParams.size(); ++i) {
            const auto& s = bn::kParams[i];
            const auto at = std::find(s.choices.begin(), s.choices.end(), renamed.is);
            if (at == s.choices.end())
                continue;
            INFO(s.key);
            bn::Preset preset;
            preset.name = "Renamed";
            preset.params.values[i] = static_cast<float>(at - s.choices.begin());
            const auto json = bn::serialisePreset(preset);
            auto old = hba::core::Json::parse(json);
            REQUIRE(hba::core::test::restoreOldLabel(old, s.key, renamed) == 1);
            const auto now = bn::parsePreset(json);
            const auto then = bn::parsePreset(old.dump());
            REQUIRE(now.has_value());
            REQUIRE(then.has_value());
            CHECK(now->params.values[i] == preset.params.values[i]);
            CHECK(then->params.values == now->params.values);
            ++choices;
        }
        CHECK(choices > 0);
    }
}
