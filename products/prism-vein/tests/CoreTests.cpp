// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pv/params.h"
#include "pv/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

TEST_CASE("Prism Vein parameter catalog is unique, normalized round-trips, and <= 64 automatable", "[core]") {
    std::set<std::string> keys;
    int autoCount = 0;
    for (const auto& s : pv::kParamSpecs) {
        CHECK(keys.insert(std::string(s.key)).second);
        CHECK(pv::findParam(s.key) == s.id);
        if (s.automatable)
            ++autoCount;

        const float nDef = pv::toNormalised(s, s.def);
        CHECK(nDef >= 0.0f);
        CHECK(nDef <= 1.0f);
        const float rt = pv::fromNormalised(s, nDef);
        CHECK(rt == Catch::Approx(s.def).margin(1e-3f));

        CHECK_FALSE(pv::formatValue(s, s.def).empty());
    }
    CHECK(autoCount <= 64);
    CHECK(pv::describeChordMask(pv::kDefaultChordMask) == "F m9");
}

TEST_CASE("Prism Vein Preset JSON round-trips parameters, chord mask, and 4 lane curves cleanly", "[core]") {
    pv::Preset orig;
    orig.name = "Test Neuro Prism";
    orig.category = "Neurofunk";
    orig.chordMask = 0x04ACu; // Eb M9
    orig.params.set(pv::ParamId::color, 0.92f);
    orig.params.set(pv::ParamId::tame, 0.67f);
    orig.params.set(pv::ParamId::shift, -5.0f);
    orig.params.set(pv::ParamId::engineMode, 1.0f);
    orig.params.set(pv::laneParam(0, pv::LaneField::shape), static_cast<float>(pv::LaneShape::custom));
    orig.curves[0] = hba::dsp::curves::square();

    const std::string json = pv::serialisePreset(orig);
    std::string err;
    const auto parsed = pv::parsePreset(json, &err);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == orig.name);
    CHECK(parsed->category == orig.category);
    CHECK(parsed->chordMask == orig.chordMask);
    CHECK(parsed->params.real(pv::ParamId::color) == Catch::Approx(0.92f).margin(1e-4f));
    CHECK(parsed->params.real(pv::ParamId::tame) == Catch::Approx(0.67f).margin(1e-4f));
    CHECK(parsed->params.real(pv::ParamId::shift) == Catch::Approx(-5.0f).margin(1e-4f));
    CHECK(parsed->params.choice(pv::ParamId::engineMode) == 1);
    CHECK(parsed->curves[0] == orig.curves[0]);

    // Only Custom lanes store a curve, as a "lane<N>Curve" point array.
    CHECK(json.find("\"lane1Curve\"") != std::string::npos);
    CHECK(json.find("\"lane2Curve\"") == std::string::npos);
    CHECK(json.find("\"curves\"") == std::string::npos);

    // Malformed JSON fails gracefully.
    CHECK_FALSE(pv::parsePreset("{not json", &err).has_value());
}

TEST_CASE("Prism Vein preset parser rejects unknown keys and bad values instead of ignoring them", "[core]") {
    std::string err;
    CHECK_FALSE(pv::parsePreset(R"({"name": "X", "colour": 0.5})", &err).has_value());
    CHECK(err.find("colour") != std::string::npos);
    CHECK_FALSE(pv::parsePreset(R"({"curves": ["[]"]})", &err).has_value());
    CHECK_FALSE(pv::parsePreset(R"({"chordMask": "Eb M9"})", &err).has_value());
    CHECK_FALSE(pv::parsePreset(R"({"engineMode": "Not A Mode"})", &err).has_value());
    CHECK_FALSE(pv::parsePreset(R"({"lane2Curve": [[0.0, 0.0, 0.0, "wobble"]]})", &err).has_value());
    CHECK_FALSE(pv::parsePreset(R"({"name": 7})", &err).has_value());

    const auto ok = pv::parsePreset(
        R"({"name": "Y", "chordMask": 1196, "lane3Curve": [[0.0, -1.0, 0.0, "line"], [0.5, 1.0, 0.0, "hold"]]})", &err);
    REQUIRE(ok.has_value());
    CHECK(ok->chordMask == 0x04ACu);
    CHECK(ok->curves[2].count == 2);
}

TEST_CASE("Prism Vein chord presets spell their named chords", "[core]") {
    // Bit n of a mask is pitch class n (C = 0). Each chord is a root plus intervals in semitones.
    struct Spelling {
        std::string_view label;
        int root;
        std::vector<int> intervals;
    };
    const std::vector<Spelling> spellings{
        {"F m9", 5, {0, 3, 7, 10, 14}},      // F Ab C Eb G
        {"Eb M9", 3, {0, 4, 7, 11, 14}},     // Eb G Bb D F
        {"F Phryg", 5, {0, 1, 3, 7}},        // F Gb Ab C
        {"Ab Lyd", 8, {0, 2, 6, 7, 11}},     // Ab Bb D Eb G: Lydian #11 over a maj9 shell
        {"C m11", 0, {0, 3, 7, 10, 14, 17}}, // C Eb G Bb D F
        {"D sus2", 2, {0, 2, 7}},            // D E A
        {"Tritone", 0, {0, 6, 5, 11}},       // C-F# and F-B
        {"F 5th", 5, {0, 7}},                // F C
    };
    REQUIRE(spellings.size() == pv::kChordPresets.size());
    for (std::size_t i = 0; i < spellings.size(); ++i) {
        const auto& chord = pv::kChordPresets[i];
        std::uint16_t expected = 0;
        for (const int interval : spellings[i].intervals)
            expected = static_cast<std::uint16_t>(expected | (1u << ((spellings[i].root + interval) % 12)));
        CAPTURE(chord.label);
        CHECK(chord.label == spellings[i].label);
        CHECK(chord.mask == expected);
        CHECK(pv::describeChordMask(chord.mask) == chord.label);
    }
    CHECK(pv::kDefaultChordMask == pv::kChordPresets[0].mask);
}
