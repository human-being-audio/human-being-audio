// SPDX-License-Identifier: AGPL-3.0-or-later
#include "hl/filter_law.h"
#include "hl/modulation.h"
#include "hl/params.h"
#include "hl/preset.h"
#include "hl/shaper_law.h"
#include "hl/wavetables.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

TEST_CASE("Parameter table invariants and formatting round-trip", "[core]") {
    int automatable = 0;
    for (std::size_t i = 0; i < hl::kParamCount; ++i) {
        const auto& s = hl::kParams[i];
        REQUIRE(static_cast<std::size_t>(s.id) == i);
        REQUIRE(!s.key.empty());
        REQUIRE(!s.name.empty());
        REQUIRE(hl::findParam(s.key) == s.id);
        if (s.automatable)
            ++automatable;

        const float normDef = hl::toNormalized(s, s.def);
        REQUIRE(normDef >= -1.0e-5f);
        REQUIRE(normDef <= 1.00001f);
        const float back = hl::fromNormalized(s, normDef);
        CHECK(back == Catch::Approx(s.def).margin(std::max(1.0e-3f, 1.0e-3f * std::abs(s.max - s.min))));

        const std::string text = hl::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = hl::parseValue(s, text);
        REQUIRE(parsed.has_value());
    }
    CHECK(automatable == hl::kAutomatableCount);
    CHECK(automatable <= 64);
}

TEST_CASE("Preset JSON serialization round-trips parameters, macros, routes, and curves", "[core]") {
    hl::Preset p;
    p.name = "Silver Prism";
    p.category = "Keys";
    p.params[hl::ParamId::oscATable] = 2.0f;
    p.params[hl::ParamId::oscAPos] = 0.64f;
    p.params[hl::ParamId::oscBFmAmt] = 0.42f;
    p.params[hl::ParamId::filt1Cutoff] = 1850.0f;
    p.params[hl::ParamId::filt2Model] = 5.0f;
    p.macroNames[0] = "Shimmer";
    p.macroNames[7] = "Space";

    const auto dst = hl::findModDest("filt1Cutoff");
    REQUIRE(dst.has_value());
    p.routes[0] = hl::ModRoute{hl::ModSource::macro1, *dst, 0.55f, {}, hl::ModSource::wheel};
    p.routes[0].map.count = 3;
    p.routes[0].map.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[1] = {0.5f, 0.72f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[2] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::smooth};

    const std::string json = hl::serializePreset(p);
    std::string err;
    const auto back = hl::parsePreset(json, &err);
    INFO(err);
    REQUIRE(back.has_value());
    CHECK(back->name == p.name);
    CHECK(back->category == p.category);
    CHECK(back->params[hl::ParamId::oscATable] == Catch::Approx(2.0f));
    CHECK(back->params[hl::ParamId::oscAPos] == Catch::Approx(0.64f).margin(1e-3f));
    CHECK(back->params[hl::ParamId::filt1Cutoff] == Catch::Approx(1850.0f).margin(1.0f));
    CHECK(back->macroNames[0] == "Shimmer");
    CHECK(back->routes[0].source == hl::ModSource::macro1);
    CHECK(back->routes[0].via == hl::ModSource::wheel);
    CHECK(back->routes[0].amount == Catch::Approx(0.55f).margin(1e-3f));
    CHECK(back->routes[0].map.count == 3);
}

TEST_CASE("All 16 wavetables are finite, zero-mean, bounded, and octave mip-limited", "[core]") {
    const auto& bank = hl::wavetableBank();
    for (int ti = 0; ti < hl::kWavetableCount; ++ti) {
        for (int fi = 0; fi < hl::kWtFrames; ++fi) {
            const auto& mip0 = bank.tables[static_cast<std::size_t>(ti)].frames[static_cast<std::size_t>(fi)].mips[0].data;
            double sum = 0.0;
            double sumSq = 0.0;
            for (int n = 0; n < hl::kWtSamples; ++n) {
                const double v = mip0[static_cast<std::size_t>(n)];
                REQUIRE(std::isfinite(v));
                REQUIRE(std::abs(v) <= 1.26);
                sum += v;
                sumSq += v * v;
            }
            CHECK(std::abs(sum / static_cast<double>(hl::kWtSamples)) < 0.02);
            const double rms = std::sqrt(sumSq / static_cast<double>(hl::kWtSamples));
            CHECK(rms > 0.20);
            CHECK(rms < 0.72);
            CHECK(mip0[hl::kWtSamples] == mip0[0]);
        }
    }
}

TEST_CASE("Shaper first antiderivatives match raw nonlinearities numerically", "[core]") {
    constexpr double h = 1.0e-5;
    for (int m = 0; m < static_cast<int>(hl::DriveMode::count); ++m) {
        const auto mode = static_cast<hl::DriveMode>(m);
        for (double u : {-1.8, -1.1, -0.75, -0.25, 0.0, 0.25, 0.75, 1.1, 1.8}) {
            const double deriv = (hl::shaperF1(mode, u + h) - hl::shaperF1(mode, u - h)) / (2.0 * h);
            const double exact = hl::shaperRaw(mode, u);
            CHECK(deriv == Catch::Approx(exact).margin(1.0e-4));
        }
    }
}
