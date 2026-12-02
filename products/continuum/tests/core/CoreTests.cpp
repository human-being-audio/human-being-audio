// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cn/dsp_law.h"
#include "cn/modulation.h"
#include "cn/modulators.h"
#include "cn/params.h"
#include "cn/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <set>

using namespace cn;

TEST_CASE("Parameter table respects Ableton Live 64-param limit and bank alignment", "[core]") {
    REQUIRE(kAutomatableParamCount == 48);
    REQUIRE(kAutomatableParamCount <= 64);
    REQUIRE(kAutomatableParamCount % 8 == 0);

    std::set<std::string_view> keys;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& s = kParams[i];
        CHECK(keys.insert(s.key).second);
        CHECK(findParam(s.key) == static_cast<ParamId>(i));
        CHECK(s.def >= s.min);
        CHECK(s.def <= s.max);
        if (s.kind != ParamKind::continuous)
            CHECK(s.choices.size() == static_cast<std::size_t>(s.max - s.min + 1.5f));
    }

    // Macros occupy exact Bank 1 (0..7)
    for (int m = 0; m < kMacroCount; ++m) {
        CHECK(static_cast<int>(macroParam(m)) == m);
        CHECK(spec(macroParam(m)).automatable);
    }
}

TEST_CASE("Parameter formatting and parsing round-trips cleanly with precision boundaries", "[core]") {
    // Precision rule: -0.04 dB must NEVER display as "0.0 dB"
    const std::string smallNeg = formatValue(spec(ParamId::ceiling), -0.04f);
    CHECK(smallNeg != "0.0 dB");
    CHECK(smallNeg.find("-0.04") != std::string::npos);

    // kHz / Hz parsing
    auto hzParsed = parseValueText(spec(ParamId::filterHz), "2.4k");
    REQUIRE(hzParsed.has_value());
    CHECK(*hzParsed == Catch::Approx(2400.0f).margin(1.0f));

    auto msParsed = parseValueText(spec(ParamId::kernelLen), "0.12 s");
    REQUIRE(msParsed.has_value());
    CHECK(*msParsed == Catch::Approx(120.0f).margin(0.5f));

    auto pctParsed = parseValueText(spec(ParamId::morph), "75%");
    REQUIRE(pctParsed.has_value());
    CHECK(*pctParsed == Catch::Approx(0.75f).margin(1e-4f));

    auto stParsed = parseValueText(spec(ParamId::transportShift), "-12 st");
    REQUIRE(stParsed.has_value());
    CHECK(*stParsed == Catch::Approx(-12.0f).margin(1e-4f));

    // Format -> parse round-trip across every parameter at min, default, max
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& s = kParams[i];
        for (float v : {s.min, s.def, s.max}) {
            const std::string txt = formatValue(s, v);
            const auto parsed = parseValueText(s, txt);
            REQUIRE(parsed.has_value());
            const float tol = s.kind == ParamKind::continuous ? std::max(0.02f, 0.02f * (s.max - s.min)) : 0.01f;
            CHECK(*parsed == Catch::Approx(v).margin(tol));
        }
    }
}

TEST_CASE("Preset JSON serialization round-trips parameters, custom curves, macros and MapCurves", "[core]") {
    Preset orig;
    orig.name = "Geodesic Choir";
    orig.category = "Transport";
    orig.params[ParamId::morph] = 0.82f;
    orig.params[ParamId::transportShift] = 7.0f;
    orig.params[ParamId::engineMode] = static_cast<float>(EngineMode::cascade);
    orig.params[modParam(0, ModField::shape)] = static_cast<float>(ModShape::custom);
    orig.curves[0] = curves::rampUp();
    orig.macroNames[0] = "Bloom";
    orig.routes[0].map = maps::make(
        {{0.0f, 0.0f, 0.0f, Segment::smooth}, {0.5f, 0.8f, 0.2f, Segment::smooth}, {1.0f, 1.0f, 0.0f, Segment::line}});

    const std::string json = serialisePreset(orig);
    std::string err;
    const auto parsed = parsePreset(json, &err);
    INFO("parse error: " << err);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == orig.name);
    CHECK(parsed->category == orig.category);
    CHECK(parsed->params[ParamId::morph] == Catch::Approx(0.82f).margin(1e-4f));
    CHECK(parsed->params[ParamId::transportShift] == Catch::Approx(7.0f).margin(1e-4f));
    CHECK(parsed->macroNames[0] == "Bloom");
    CHECK(parsed->routes[0].map.count == 3);
}
