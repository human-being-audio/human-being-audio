#include "tf/feel.h"
#include "tf/modulation.h"
#include "tf/params.h"

#include <algorithm>
#include <array>
#include <string>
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
    CHECK(p[ParamId::coupling] == Approx(0.0f));
    CHECK_FALSE(p.on(ParamId::phaseReset));
    CHECK(p.choice(ParamId::tractMode) == static_cast<int>(VocalTractMode::tube));
    CHECK(p.choice(ParamId::filterType) == static_cast<int>(FilterType::ladder));
    CHECK(p[ParamId::cutoff] == Approx(680.0f));
    CHECK(spec(ParamId::cutoff).min == Approx(28.0f));
    CHECK(spec(ParamId::cutoff).max == Approx(18000.0f));
    CHECK(p[ParamId::subFuse] == Approx(0.0f));
    CHECK(p[ParamId::drive] == Approx(0.18f));
    CHECK(p[ParamId::weight] == Approx(0.10f));
    CHECK(choices::modRate.front() == "32 bars");
    CHECK(kModRateQuarters.front() == 128.0);
    CHECK(spec(ParamId::fbTime).choices.size() == 5);
    CHECK(kFbCycles[static_cast<std::size_t>(p.choice(ParamId::fbTime))] == 1.0);
    CHECK(p[ParamId::subSplit] == Approx(2.5f));
    CHECK(spec(ParamId::subSplit).min == Approx(1.5f));
    CHECK(spec(ParamId::subSplit).max == Approx(6.0f));
    CHECK(spec(ParamId::subSplit).unit == Unit::harmonic);
    CHECK(findParam("subSplit") == ParamId::subSplit);
    CHECK_FALSE(findParam("subFreq").has_value());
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
    CHECK(formatValue(spec(ParamId::tractMode), 2.0f) == "Cavity");
    CHECK(formatValue(spec(ParamId::limit), 1.0f) == "On");
    CHECK(formatValue(spec(ParamId::cutoff), 680.0f) == "680 Hz");
    CHECK(formatValue(spec(ParamId::cutoff), 2400.0f) == "2.40 kHz");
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

TEST_CASE("positions, types, voicing, the amp's times and Limit are settings the host does not automate") {
    constexpr std::array<std::string_view, 47> kSettings{
        "phaseReset",    "beatLock",     "punchMs",      "aRatio",       "bRatio",       "aPhase",      "bPhase",
        "aPm",           "bPm",          "aModel",       "bModel",       "stack",        "spread",      "fbTime",
        "fbAmount",      "drift",        "tractMode",    "vowelA",       "vowelB",       "tractPos",    "foldType",
        "filterType",    "filterPos",    "filterRouting","filter2Type",  "fEnvAttack",   "fEnvRelease", "fEnvVel",
        "chorusRate",    "sculptCount",  "sculptSpread", "sculptMode",   "midGain",      "sideGain",    "subSplit",
        "fit",           "subOctave",    "growlLevel",   "ampAttack",    "ampVelocity",  "limit",       "quality",
        "playMode",      "glideMode",    "bendRange",    "octave",       "glideCurve"};
    std::array<bool, kParamCount> modulatorField{};
    for (int mod = 0; mod < kModCount; ++mod)
        for (int f = 0; f < kModFieldCount; ++f)
            modulatorField[static_cast<std::size_t>(modParam(mod, static_cast<ModField>(f)))] = true;
    for (int i = 0; i < kParamCount; ++i) {
        const auto& s = kParams[static_cast<std::size_t>(i)];
        if (modulatorField[static_cast<std::size_t>(i)])
            continue;
        const bool setting = std::find(kSettings.begin(), kSettings.end(), s.key) != kSettings.end();
        CAPTURE(s.key);
        INFO("Automating a parameter, or no longer automating it, changes what a Live session records and "
             "spends one of Live's 64: decide that on purpose, then update kSettings here");
        CHECK(s.automatable == !setting);
    }
}

TEST_CASE("the sub split is Sub split times the note, held between 30 and 400 Hz") {
    CHECK(subSplitHz(2.75, 43.6535) == Approx(120.047).epsilon(1e-4));
    CHECK(subSplitHz(1.5, 16.0) == kSubSplitMinHz);
    CHECK(subSplitHz(6.0, 220.0) == kSubSplitMaxHz);
    CHECK(kSubSplitMinHz == 30.0);
    CHECK(kSubSplitMaxHz == 400.0);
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
    CHECK(parseValueText(spec(ParamId::cutoff), "680 Hz") == Approx(680.0f));
    CHECK(parseValueText(spec(ParamId::cutoff), "2.4k") == Approx(2400.0f));
    CHECK(parseValueText(spec(ParamId::fit), "45") == Approx(45.0f));
    CHECK(parseValueText(spec(ParamId::tractShift), "+3 st") == Approx(3.0f));
    CHECK(parseValueText(spec(ParamId::tractMode), "formant") == Approx(1.0f));
    CHECK(parseValueText(spec(ParamId::mod1Mode), "envelope") == Approx(2.0f));
    CHECK(parseValueText(spec(ParamId::limit), "off") == Approx(0.0f));
    // Out of range clamps; nonsense is refused.
    CHECK(parseValueText(spec(ParamId::coupling), "250") == Approx(1.0f));
    CHECK_FALSE(parseValueText(spec(ParamId::coupling), "loud").has_value());
    CHECK_FALSE(parseValueText(spec(ParamId::xover), "100 ms").has_value());
    CHECK_FALSE(parseValueText(spec(ParamId::coupling), "").has_value());
}

TEST_CASE("each modulator's musical time: a straight length, a feel, a speed in steps and swing") {
    // Fourteen fields each, in the table's order.
    CHECK(kModFieldCount == 14);
    CHECK(kParamCount == static_cast<int>(ParamId::mod1On) + kModCount * kModFieldCount + 5);
    for (int mod = 0; mod < kModCount; ++mod) {
        const std::string n = std::to_string(mod + 1);
        CAPTURE(mod);
        CHECK(static_cast<int>(modParam(mod, ModField::feel)) == static_cast<int>(modParam(mod, ModField::loop)) + 1);
        CHECK(spec(modParam(mod, ModField::feel)).key == "mod" + n + "Feel");
        CHECK(spec(modParam(mod, ModField::speed)).key == "mod" + n + "Speed");
        CHECK(spec(modParam(mod, ModField::swing)).key == "mod" + n + "Swing");
        CHECK(spec(modParam(mod, ModField::feel)).name == "Mod " + n + " feel");
        CHECK(spec(modParam(mod, ModField::speed)).name == "Mod " + n + " speed");
        CHECK(spec(modParam(mod, ModField::swing)).name == "Mod " + n + " swing");
    }
    // The lengths are straight: triplets are a feel.
    CHECK(choices::modRate.size() == 11);
    for (const auto label : choices::modRate)
        CHECK(label.back() != 'T');
    CHECK(choices::modFeel[2] == "Triplet");
    const auto p = Params::defaults();
    const std::array<double, kModCount> lengths{8.0, 2.0, 1.0, 0.5, 2.0, 16.0}; // 2 bars, 1/2, 1/4, 1/8, 1/2, 4 bars
    for (int mod = 0; mod < kModCount; ++mod) {
        CAPTURE(mod);
        CHECK(kModRateQuarters[static_cast<std::size_t>(p.choice(modParam(mod, ModField::rate)))] ==
              lengths[static_cast<std::size_t>(mod)]);
        CHECK(p.choice(modParam(mod, ModField::feel)) == 0);
        CHECK(p[modParam(mod, ModField::speed)] == 1.0f);
        CHECK(p[modParam(mod, ModField::swing)] == 0.5f);
    }

    const auto& feel = spec(ParamId::mod1Feel);
    CHECK(feel.kind == ParamKind::choice);
    CHECK_FALSE(feel.automatable);
    CHECK_FALSE(modDestFor(ParamId::mod1Feel).has_value());

    // Speed: x1/4..x4 on a logarithmic scale with x1 in the middle, a destination reaching two octaves.
    const auto& speed = spec(ParamId::mod1Speed);
    CHECK(speed.min == 0.25f);
    CHECK(speed.max == 4.0f);
    CHECK(speed.skew == 0.0f);
    CHECK(speed.unit == Unit::speed);
    CHECK_FALSE(speed.automatable);
    CHECK(toNormalised(speed, 1.0f) == Approx(0.5f));
    REQUIRE(modDestFor(ParamId::mod1Speed).has_value());
    CHECK(modDestInfo(*modDestFor(ParamId::mod1Speed)).scale == ModScale::octaves);
    CHECK(modDestInfo(*modDestFor(ParamId::mod1Speed)).reach == 2.0);

    // Swing: 50 % (straight) to 75 %, a linear destination reaching half its range.
    const auto& swing = spec(ParamId::mod6Swing);
    CHECK(swing.min == 0.5f);
    CHECK(swing.max == 0.75f);
    CHECK(swing.unit == Unit::percent);
    CHECK_FALSE(swing.automatable);
    REQUIRE(modDestFor(ParamId::mod6Swing).has_value());
    CHECK(modDestInfo(*modDestFor(ParamId::mod6Swing)).scale == ModScale::linear);
    CHECK(modDestInfo(*modDestFor(ParamId::mod6Swing)).reach == Approx(0.125));
}

TEST_CASE("a speed shows the step it plays and reads back as that step") {
    const auto& speed = spec(ParamId::mod3Speed);
    // Every step round-trips: shown, typed back, the same value and text.
    for (std::size_t i = 0; i < hba::dsp::kLaneSpeeds.size(); ++i) {
        const auto value = static_cast<float>(hba::dsp::kLaneSpeeds[i]);
        const std::string shown = formatValue(speed, value);
        CAPTURE(shown);
        CHECK(shown == hba::dsp::kLaneSpeedLabels[i]);
        const auto parsed = parseValueText(speed, shown);
        REQUIRE(parsed.has_value());
        CHECK(*parsed == value);
        CHECK(formatValue(speed, *parsed) == shown);
    }
    CHECK(formatValue(speed, 2.0f) == "×2");
    CHECK(parseValueText(speed, "×2") == Approx(2.0f));
    CHECK(formatValue(speed, *parseValueText(speed, "×2")) == "×2");
    CHECK(formatValue(speed, 2.0f / 3.0f) == "÷1.5");
    // Between two steps it shows (and a typed value lands on) the nearer, by ratio: what the engine plays.
    CHECK(formatValue(speed, 1.3f) == "×1.5");
    CHECK(formatValue(speed, 1.22f) == "×1");
    CHECK(parseValueText(speed, "1.3") == Approx(1.5f));
    for (const char* typed : {"x2", "×2", "2", "*2", "double", " x 2 "}) {
        CAPTURE(typed);
        CHECK(parseValueText(speed, typed) == Approx(2.0f));
    }
    for (const char* typed : {"÷2", "/2", "1/2", "0.5", "half"}) {
        CAPTURE(typed);
        CHECK(parseValueText(speed, typed) == Approx(0.5f));
    }
    CHECK(parseValueText(speed, "÷3") == Approx(1.0f / 3.0f));
    CHECK(parseValueText(speed, "x16") == Approx(4.0f));
    CHECK_FALSE(parseValueText(speed, "fast").has_value());
    CHECK_FALSE(parseValueText(speed, "").has_value());
}

TEST_CASE("swing shows and reads as a percentage, and a feel by its name") {
    const auto& swing = spec(ParamId::mod2Swing);
    CHECK(formatValue(swing, 0.5f) == "50 %");
    CHECK(formatValue(swing, 0.75f) == "75 %");
    CHECK(parseValueText(swing, "60 %") == Approx(0.6f));
    CHECK(formatValue(swing, *parseValueText(swing, "60 %")) == "60 %");
    CHECK(parseValueText(swing, "66") == Approx(0.66f));
    CHECK(parseValueText(swing, "90 %") == Approx(0.75f)); // clamped
    CHECK(parseValueText(swing, "10") == Approx(0.5f));
    const auto& feel = spec(ParamId::mod2Feel);
    CHECK(formatValue(feel, 0.0f) == "Straight");
    CHECK(formatValue(feel, 2.0f) == "Triplet");
    CHECK(parseValueText(feel, "dotted") == Approx(1.0f));
}
