// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/params.h"
#include "vl/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string_view>

TEST_CASE("Valence parameter table is complete, unique, and round-trips normalization", "[core]") {
    std::set<std::string_view> keys;
    for (std::size_t i = 0; i < vl::kParamCount; ++i) {
        const auto& s = vl::kParams[i];
        CHECK(static_cast<std::size_t>(s.id) == i);
        CHECK(keys.insert(s.key).second);
        CHECK(vl::findParam(s.key) == s.id);
        CHECK(s.def >= s.min);
        CHECK(s.def <= s.max);

        const float n = vl::toNormalised(s, s.def);
        CHECK(n >= 0.0f);
        CHECK(n <= 1.0f);
        const float back = vl::fromNormalised(s, n);
        CHECK(back == Catch::Approx(s.def).margin(1.0e-3f * (s.max - s.min) + 1.0e-4f));
        CHECK_FALSE(vl::formatValue(s, s.def).empty());
    }
}

TEST_CASE("Valence preset JSON serializes and parses losslessly", "[core]") {
    vl::Preset p;
    p.name = "Test HyperLead";
    p.category = "Leads";
    p.params[vl::ParamId::cutoff1] = 4200.0f;
    p.params[vl::ParamId::hyperDensity] = 7.5f;
    p.params[vl::ParamId::satType] = static_cast<float>(vl::SatType::parabolicC1);
    p.params[vl::ParamId::vintageAir] = 1.0f;

    const std::string json = vl::serialisePreset(p);
    std::string err;
    const auto parsed = vl::parsePreset(json, &err);
    INFO("parse error: " << err);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == p.name);
    CHECK(parsed->category == p.category);
    CHECK(parsed->params[vl::ParamId::cutoff1] == Catch::Approx(4200.0f).margin(0.5f));
    CHECK(parsed->params[vl::ParamId::hyperDensity] == Catch::Approx(7.5f).margin(0.01f));
    CHECK(parsed->params.choice(vl::ParamId::satType) == static_cast<int>(vl::SatType::parabolicC1));
    CHECK(parsed->params.flag(vl::ParamId::vintageAir));
}

TEST_CASE("Valence curve shapes round-trip and skip what does not parse", "[core]") {
    hba::dsp::Curve curve{};
    hba::dsp::addPoint(curve, {0.0f, -1.0f, 0.3f, hba::dsp::Segment::line});
    hba::dsp::addPoint(curve, {0.4f, 0.8f, 0.0f, hba::dsp::Segment::hold});
    const std::vector<vl::CurveShape> shapes{{"Mine", curve}, {"Two", curve}};
    const auto back = vl::parseCurveShapes(vl::serialiseCurveShapes(shapes));
    REQUIRE(back.size() == 2);
    CHECK(back[0].name == "Mine");
    CHECK(back[1].curve == curve);

    CHECK(vl::parseCurveShapes("not json").empty());
    const auto partial = vl::parseCurveShapes(R"({"shapes": [{"name": "Bad", "points": 3},
        {"name": "Good", "points": [[0.0, 0.5, 0.0, "line"]]}]})");
    REQUIRE(partial.size() == 1);
    CHECK(partial[0].name == "Good");
}

TEST_CASE("Valence macro names and favourite lists round-trip", "[core]") {
    vl::Preset preset;
    preset.macroNames[0] = "Tone";
    preset.macroNames[7] = "Space";
    const auto back = vl::parsePreset(vl::serialisePreset(preset));
    REQUIRE(back.has_value());
    CHECK(back->macroNames[0] == "Tone");
    CHECK(back->macroNames[3].empty());
    CHECK(back->macroNames[7] == "Space");
    CHECK(vl::serialisePreset(vl::Preset{}).find("macroNames") == std::string::npos); // none set, none written

    const std::vector<std::string> names{"Asym Reese Monolith", "Comb Neuro Metallic"};
    CHECK(vl::parseNameList(vl::serialiseNameList(names)) == names);
    CHECK(vl::parseNameList("{}").empty());
}

TEST_CASE("Valence reads typed values the way it writes them", "[core]") {
    using vl::ParamId;
    const auto read = [](ParamId id, const char* text) { return vl::parseValueText(vl::spec(id), text); };
    CHECK(read(ParamId::cutoff1, "2.4k") == Catch::Approx(2400.0f));
    CHECK(read(ParamId::cutoff1, "800 Hz") == Catch::Approx(800.0f));
    CHECK(read(ParamId::ampDecay, "350 ms") == Catch::Approx(0.35f));
    CHECK(read(ParamId::ampDecay, "350") == Catch::Approx(0.35f)); // more than the range in seconds: ms
    CHECK(read(ParamId::ampDecay, "1.5") == Catch::Approx(1.5f));
    CHECK(read(ParamId::res1, "40%") == Catch::Approx(0.4f));
    CHECK(read(ParamId::res1, "40") == Catch::Approx(0.4f));
    CHECK(read(ParamId::filtEnvAmt, "-25") == Catch::Approx(-0.25f));
    CHECK(read(ParamId::outputGain, "-3 dB") == Catch::Approx(-3.0f));
    CHECK(read(ParamId::osc2Semi, "+7 st") == Catch::Approx(7.0f));
    CHECK(read(ParamId::oscBalance, "70:30") == Catch::Approx(-0.4f));
    CHECK(read(ParamId::oscBalance, "O1:65%") == Catch::Approx(-0.3f));
    CHECK(read(ParamId::oscBalance, "O2:65%") == Catch::Approx(0.3f));
    CHECK(read(ParamId::oscBalance, "50/50") == Catch::Approx(0.0f));
    // Whatever the instrument writes, it reads back.
    for (const auto id : {ParamId::oscBalance, ParamId::filterBalance, ParamId::cutoff1, ParamId::ampDecay,
                          ParamId::outputGain, ParamId::osc2Fine, ParamId::res1}) {
        const auto& s = vl::spec(id);
        for (float n : {0.0f, 0.2f, 0.5f, 0.8f, 1.0f}) {
            const float v = vl::fromNormalised(s, n);
            const auto back = vl::parseValueText(s, vl::formatValue(s, v));
            REQUIRE(back.has_value());
            CHECK(vl::toNormalised(s, *back) == Catch::Approx(n).margin(0.02));
        }
    }
    CHECK(read(ParamId::filterBalance, "F1 70") == Catch::Approx(-0.7f));
    CHECK(read(ParamId::cutoffLink, "on") == Catch::Approx(1.0f));
    CHECK(read(ParamId::filt1Type, "ladder 24") == Catch::Approx(2.0f));
    CHECK(read(ParamId::cutoff1, "99999") == Catch::Approx(20000.0f)); // clamped
    CHECK_FALSE(read(ParamId::cutoff1, "loud").has_value());
    CHECK_FALSE(read(ParamId::res1, "3 dB").has_value());

    // Each note value has a rate that selects it.
    for (int i = 0; i < vl::kSyncDivisionCount; ++i)
        CHECK(vl::formatSyncDivision(vl::syncDivisionRate(i)) == vl::syncDivisionLabel(i));
}
