// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ss/dsp_law.h"
#include "ss/groove.h"
#include "ss/modulation.h"
#include "ss/param_help.h"
#include "ss/params.h"
#include "ss/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>

TEST_CASE("Hatflux parameter catalog, normalization, and formatting round-trip", "[core][params]") {
    REQUIRE(ss::kFeaturedCount == 64);
    REQUIRE(ss::kParamHelp.size() == ss::kParamCount);

    for (std::size_t i = 0; i < ss::kParamCount; ++i) {
        const auto& s = ss::kParams[i];
        REQUIRE(static_cast<std::size_t>(s.id) == i);
        REQUIRE(ss::findParam(s.key) == s.id);
        const float normDef = ss::toNormalized(s, s.def);
        REQUIRE(normDef >= 0.0f);
        REQUIRE(normDef <= 1.0f);
        const float back = ss::fromNormalized(s, normDef);
        REQUIRE(back == Catch::Approx(s.def).margin(std::max(1.0e-3f, std::abs(s.max - s.min) * 1.0e-3f)));

        const std::string text = ss::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = ss::parseValue(s, text);
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == Catch::Approx(s.def).margin(std::max(0.05f, std::abs(s.max - s.min) * 0.01f)));
    }

    // ASCII parsing for Unicode labels
    REQUIRE(ss::parseValue(ss::spec(ss::ParamId::quality), "4x") == Catch::Approx(2.0f));
    REQUIRE(ss::parseValue(ss::spec(ss::ParamId::bendRange), "12") == Catch::Approx(2.0f));
    REQUIRE(ss::parseValue(ss::spec(ss::ParamId::grooveHatLen), "13 steps") == Catch::Approx(13.0f));
}

TEST_CASE("Hatflux preset JSON, via-scaled matrix, 4-lane groove & GM SMF MIDI export", "[core][preset]") {
    ss::Preset p;
    p.name = "UKG 2-Step Bronze";
    p.category = "UKG Top-Loops";
    p.params[ss::ParamId::metalLogic] = 1.0f;
    p.params[ss::ParamId::plateAlloy] = 0.0f;
    p.params[ss::ParamId::clutchOpen] = 0.34f;
    p.params[ss::ParamId::shakerModel] = 2.0f;
    p.params[ss::ParamId::grooveMode] = 1.0f;
    p.params[ss::ParamId::grooveHatLen] = 16.0f;
    p.params[ss::ParamId::grooveShkLen] = 13.0f;
    p.macroNames = {"Clutch", "Metal", "Bronze", "Shaker", "Decay", "Air", "Drive", "Room"};
    p.routes[0] = ss::Matrix::route(ss::ModSource::clutch, ss::ParamId::metalBpFreq, 0.45f, {}, ss::ModSource::macro1);
    p.routes[1] = ss::Matrix::route(ss::ModSource::mod1, ss::ParamId::plateStrike, -0.35f, {}, ss::ModSource::vel);
    p.groove = ss::makeUkgGroovePattern();
    p.groove.lanes[0][5].timing = 18;
    p.groove.lanes[0][5].ratchet = 3;
    p.groove.lanes[0][5].prob = 80;

    const std::string json = ss::serializePreset(p);
    std::string err;
    const auto parsed = ss::parsePreset(json, &err);
    REQUIRE(parsed.has_value());
    REQUIRE(err.empty());
    REQUIRE(parsed->name == p.name);
    REQUIRE(parsed->category == p.category);
    REQUIRE(parsed->params[ss::ParamId::clutchOpen] == Catch::Approx(0.34f).margin(1e-3f));
    REQUIRE(parsed->params[ss::ParamId::grooveShkLen] == Catch::Approx(13.0f));
    REQUIRE(parsed->routes[0].source == ss::ModSource::clutch);
    REQUIRE(parsed->routes[0].via == ss::ModSource::macro1);
    REQUIRE(parsed->groove == p.groove);

    const auto grooveBack = ss::parseGroove(ss::serialiseGroove(p.groove));
    REQUIRE(grooveBack == p.groove);

    const auto midi = ss::buildGrooveMidiBytes(p.groove, {16, 13, 16, 16}, 2, 0.22f, 0.0f, 134.0, 2);
    REQUIRE(midi.size() > 64);
    REQUIRE(midi[0] == 'M');
    REQUIRE(midi[1] == 'T');
    REQUIRE(midi[2] == 'h');
    REQUIRE(midi[3] == 'd');
}

TEST_CASE("ADAA1 Console Drive F1' == F0 derivative and Foot-Clutch physical laws hold", "[core][math]") {
    constexpr double h = 1.0e-5;
    for (int k = -40; k <= 40; ++k) {
        const double x = static_cast<double>(k) * 0.14;
        const double numF0 =
            (ss::law::consoleAntiderivative1(x + h) - ss::law::consoleAntiderivative1(x - h)) / (2.0 * h);
        const double exact = ss::law::consoleTransfer(x);
        REQUIRE(numF0 == Catch::Approx(exact).margin(1.0e-5));
    }

    // Clutch decay rises monotonically from tight closed to wide open; half-open slosh peaks around 0.36
    REQUIRE(ss::law::clutchDecayScale(0.0) < ss::law::clutchDecayScale(0.5));
    REQUIRE(ss::law::clutchDecayScale(0.5) < ss::law::clutchDecayScale(1.0));
    REQUIRE(ss::law::clutchSloshFactor(0.36) > ss::law::clutchSloshFactor(0.0));
    REQUIRE(ss::law::clutchSloshFactor(0.36) > ss::law::clutchSloshFactor(1.0));
}
