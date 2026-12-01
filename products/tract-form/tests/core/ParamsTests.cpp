#include "tf/modulation.h"
#include "tf/params.h"

#include <array>
#include <string_view>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

using Catch::Approx;
using namespace tf;

TEST_CASE("every parameter round-trips through its normalised position") {
    const auto index = GENERATE(range(0, kParamCount));
    const auto& p = kParams[static_cast<std::size_t>(index)];
    CAPTURE(p.key);

    CHECK(fromNormalised(p, 0.0f) == Approx(p.min));
    CHECK(fromNormalised(p, 1.0f) == Approx(p.max));
    CHECK(fromNormalised(p, toNormalised(p, p.def)) == Approx(p.def).margin(1e-3));

    const auto position = GENERATE(0.1f, 0.37f, 0.5f, 0.93f);
    const float real = fromNormalised(p, position);
    CHECK(real >= p.min);
    CHECK(real <= p.max);
    if (p.kind == ParamKind::continuous) CHECK(toNormalised(p, real) == Approx(position).margin(1e-4));
}

TEST_CASE("parameters are found by key") {
    CHECK(findParam("coupling") == ParamId::coupling);
    CHECK(findParam("mod3Depth") == modParam(2, ModField::depth));
    CHECK(findParam("macro8") == macroParam(7));
    CHECK_FALSE(findParam("nope").has_value());
    CHECK_FALSE(findParam("velSens").has_value());
    CHECK_FALSE(findParam("lane1Target").has_value());
}

TEST_CASE("defaults match the design") {
    const auto p = Params::defaults();
    CHECK(p[ParamId::coupling] == Approx(0.72f));
    CHECK(p.on(ParamId::phaseReset));
    CHECK(choices::vowel[static_cast<std::size_t>(p.choice(ParamId::vowelA))] == "æ");
    CHECK(kModRateQuarters[static_cast<std::size_t>(p.choice(ParamId::mod2Rate))] == 1.0);
    // Rates reach 32 bars.
    CHECK(choices::modRate.front() == "32 bars");
    CHECK(kModRateQuarters.front() == 128.0);
    // Reach and Drive sit where a velocity-0 note plays them; the default velocity routes bring a
    // full-velocity note to 96 and 0.42.
    CHECK(p[ParamId::reach] == Approx(96.0f * std::exp2(-1.5f * 0.35f)).epsilon(1e-4));
    CHECK(p[ParamId::drive] == Approx(0.42f - 0.25f * 0.35f));
    CHECK(spec(ParamId::reach).min == Approx(2.0f));
    CHECK(spec(ParamId::reach).max == Approx(256.0f));
    CHECK(p[ParamId::weight] == Approx(0.3f));
    CHECK(spec(ParamId::fbTime).choices.size() == 5);
    CHECK(kFbCycles[static_cast<std::size_t>(p.choice(ParamId::fbTime))] == 1.0);
    // The sub/growl split is a harmonic of the note: 2.75 is 120 Hz at F1.
    CHECK(p[ParamId::subSplit] == Approx(2.75f));
    CHECK(spec(ParamId::subSplit).min == Approx(1.5f));
    CHECK(spec(ParamId::subSplit).max == Approx(6.0f));
    CHECK(spec(ParamId::subSplit).unit == Unit::harmonic);
    CHECK(findParam("subSplit") == ParamId::subSplit);
    CHECK_FALSE(findParam("subFreq").has_value());
    // Free modulators go down to 0.01 Hz.
    CHECK(spec(ParamId::mod1Hz).min == Approx(0.01f));
}

TEST_CASE("values are formatted for display") {
    CHECK(formatValue(spec(ParamId::coupling), 0.72f) == "72 %");
    CHECK(formatValue(spec(ParamId::aPm), -0.48f) == "-48 %");
    CHECK(formatValue(spec(ParamId::aDetune), 7.2f) == "+7.2 ct");
    CHECK(formatValue(spec(ParamId::glide), 12.5f) == "12.5 ms");
    CHECK(formatValue(spec(ParamId::xover), 100.0f) == "100 Hz");
    CHECK(formatValue(spec(ParamId::mod1Hz), 0.5f) == "0.50 Hz");
    CHECK(formatValue(spec(ParamId::mod1Hz), 12.5f) == "12.5 Hz");
    CHECK(formatValue(spec(ParamId::sideGain), 4.2f) == "+4.2 dB");
    CHECK(formatValue(spec(ParamId::ceiling), -0.3f) == "-0.3 dB");
    CHECK(formatValue(spec(ParamId::aRatio), 1.0f) == "×1.000");
    CHECK(formatValue(spec(ParamId::sculptSpread), 2.0f) == "×2.000");
    // Two significant figures below 1 Hz.
    CHECK(formatValue(spec(ParamId::mod1Hz), 0.05f) == "0.050 Hz");
    CHECK(formatValue(spec(ParamId::mod1Hz), 0.012f) == "0.012 Hz");
    CHECK(formatValue(spec(ParamId::mod1Hz), 0.01f) == "0.010 Hz");
    CHECK(formatValue(spec(ParamId::mod1Hz), 0.25f) == "0.25 Hz");
    CHECK(formatValue(spec(ParamId::bPhase), 180.0f) == "180°");
    CHECK(formatValue(spec(ParamId::vowelB), 5.0f) == "u");
    CHECK(formatValue(spec(ParamId::limit), 1.0f) == "On");
    CHECK(formatValue(spec(ParamId::reach), 96.0f) == "×96");
    CHECK(formatValue(spec(ParamId::fbTime), 2.0f) == "1 cyc");
    CHECK(formatValue(spec(ParamId::fbTime), 4.0f) == "4 cyc");
    CHECK(formatValue(spec(ParamId::sculpt), 6.0f) == "×6.0");
    CHECK(formatValue(spec(ParamId::subSplit), 4.0f) == "×4.0");
    CHECK(formatValue(spec(ParamId::mod1Mode), 2.0f) == "Envelope");
}

TEST_CASE("the eight macros are the first eight host parameters and Live sees at most 64") {
    for (int k = 0; k < kMacroCount; ++k) {
        const auto& s = kParams[static_cast<std::size_t>(k)];
        CAPTURE(k);
        CHECK(s.key == "macro" + std::to_string(k + 1));
        CHECK(s.automatable);
        CHECK(s.kind == ParamKind::continuous);
        CHECK(s.min == 0.0f);
        CHECK(s.max == 1.0f);
        CHECK(s.def == 0.0f);
        CHECK_FALSE(modDestFor(static_cast<ParamId>(k)).has_value()); // a macro moves, it is not moved
    }
    int automatable = 0;
    for (const auto& s : kParams)
        automatable += s.automatable ? 1 : 0;
    CHECK(automatable <= 64);
    // Of a modulator, only its depth is a performance control.
    for (int mod = 0; mod < kModCount; ++mod)
        for (int f = 0; f < kModFieldCount; ++f)
            CHECK(spec(modParam(mod, static_cast<ModField>(f))).automatable ==
                  (static_cast<ModField>(f) == ModField::depth));
}

TEST_CASE("a typed value reads back what formatValue writes, for every continuous parameter") {
    const auto index = GENERATE(range(0, kParamCount));
    const auto& p = kParams[static_cast<std::size_t>(index)];
    CAPTURE(p.key);
    for (const float position : {0.0f, 0.13f, 0.5f, 0.77f, 1.0f}) {
        const float real = fromNormalised(p, position);
        const std::string shown = formatValue(p, real);
        CAPTURE(shown);
        const auto parsed = parseValueText(p, shown);
        REQUIRE(parsed.has_value());
        // What the display shows is what typing it back gives.
        CHECK(formatValue(p, *parsed) == shown);
    }
}

TEST_CASE("typed values take the forms a player types") {
    // Ratios read with the times sign before or after, or none.
    for (const char* typed : {"x2", "×2", "2x", "2×", "2", "×2.000"}) {
        CAPTURE(typed);
        CHECK(parseValueText(spec(ParamId::aRatio), typed) == Approx(2.0f));
    }
    CHECK(parseValueText(spec(ParamId::mod1Hz), "0.050 Hz") == Approx(0.05f));
    CHECK(parseValueText(spec(ParamId::coupling), "40") == Approx(0.4f));
    CHECK(parseValueText(spec(ParamId::coupling), "40%") == Approx(0.4f));
    CHECK(parseValueText(spec(ParamId::aPm), "-25 %") == Approx(-0.25f));
    CHECK(parseValueText(spec(ParamId::xover), "0.2k") == Approx(200.0f));
    CHECK(parseValueText(spec(ParamId::xover), "150 hz") == Approx(150.0f));
    CHECK(parseValueText(spec(ParamId::ampRelease), "0.5 s") == Approx(500.0f));
    CHECK(parseValueText(spec(ParamId::ampRelease), "350") == Approx(350.0f));
    CHECK(parseValueText(spec(ParamId::sideGain), "-3 dB") == Approx(-3.0f));
    CHECK(parseValueText(spec(ParamId::reach), "x24") == Approx(24.0f));
    CHECK(parseValueText(spec(ParamId::reach), "×24") == Approx(24.0f));
    CHECK(parseValueText(spec(ParamId::fit), "45") == Approx(45.0f));
    CHECK(parseValueText(spec(ParamId::tractShift), "+3 st") == Approx(3.0f));
    CHECK(parseValueText(spec(ParamId::vowelA), "I") == Approx(3.0f));
    CHECK(parseValueText(spec(ParamId::mod1Mode), "envelope") == Approx(2.0f));
    CHECK(parseValueText(spec(ParamId::limit), "off") == Approx(0.0f));
    // Out of range clamps; nonsense is refused.
    CHECK(parseValueText(spec(ParamId::coupling), "250") == Approx(1.0f));
    CHECK_FALSE(parseValueText(spec(ParamId::coupling), "loud").has_value());
    CHECK_FALSE(parseValueText(spec(ParamId::xover), "100 ms").has_value());
    CHECK_FALSE(parseValueText(spec(ParamId::coupling), "").has_value());
}
