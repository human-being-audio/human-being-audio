// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hba/core/preset_json.h"
#include "hba/core/test/renamed.h"
#include "hba/core/user_library.h"

#include <algorithm>
#include <array>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {
enum class TestKind { continuous, choice, toggle };

struct TestSpec {
    TestKind kind = TestKind::continuous;
    float low = 0.0f;
    float high = 1.0f;
    float def = 0.5f;
    std::span<const std::string_view> choices{};
};

float clampTest(const TestSpec& s, float v) { return std::clamp(v, s.low, s.high); }

constexpr std::array<std::string_view, 3> kChoices{"Alpha", "Beta", "Gamma"};
} // namespace

TEST_CASE("jsonStringOr and jsonBoolOr tolerate missing and mistyped JSON fields", "[core][json]") {
    const hba::core::Json j = {
        {"name", "Sub Lock"}, {"badName", 42}, {"enabled", true}, {"numBool", 1}, {"badBool", "yes"},
    };
    CHECK(hba::core::jsonStringOr(j, "name", "fallback") == "Sub Lock");
    CHECK(hba::core::jsonStringOr(j, "badName", "fallback") == "fallback");
    CHECK(hba::core::jsonStringOr(j, "missing", "fallback") == "fallback");
    CHECK(hba::core::jsonStringOr(hba::core::Json(123), "name", "fallback") == "fallback");

    CHECK(hba::core::jsonBoolOr(j, "enabled", false));
    CHECK_FALSE(hba::core::jsonBoolOr(j, "numBool", false));
    CHECK_FALSE(hba::core::jsonBoolOr(j, "badBool", false));
    CHECK(hba::core::jsonBoolOr(j, "missing", true));
}

TEST_CASE("readParamJson and writeParamJson guard NaN, Inf, choices, and empty choice lists", "[core][json]") {
    const TestSpec contSpec{.kind = TestKind::continuous, .low = 0.0f, .high = 1.0f, .def = 0.25f};
    const auto ok = hba::core::readParamJson(contSpec, hba::core::Json(0.75), clampTest);
    REQUIRE(ok.has_value());
    CHECK(*ok == Catch::Approx(0.75f));

    // Non-finite numbers and wrong types return nullopt / fall back to spec default.
    const auto nanVal =
        hba::core::readParamJson(contSpec, hba::core::Json(std::numeric_limits<double>::quiet_NaN()), clampTest);
    CHECK_FALSE(nanVal.has_value());

    const auto writtenInf = hba::core::writeParamJson(contSpec, std::numeric_limits<float>::infinity(), clampTest);
    CHECK(writtenInf.get<double>() == Catch::Approx(0.25));

    // Toggle round-trip.
    const TestSpec toggleSpec{.kind = TestKind::toggle, .low = 0.0f, .high = 1.0f, .def = 0.0f};
    CHECK(hba::core::readParamJson(toggleSpec, hba::core::Json(true), clampTest).value_or(-1.0f) ==
          Catch::Approx(1.0f));
    CHECK(hba::core::writeParamJson(toggleSpec, 1.0f, clampTest).get<bool>());

    // Choice clamping and empty choice safety.
    const TestSpec choiceSpec{.kind = TestKind::choice, .low = 0.0f, .high = 2.0f, .def = 1.0f, .choices = kChoices};
    CHECK(hba::core::writeParamJson(choiceSpec, 99.0f, clampTest).get<std::string>() == "Gamma");
    CHECK(hba::core::writeParamJson(choiceSpec, -5.0f, clampTest).get<std::string>() == "Alpha");
    CHECK(hba::core::readParamJson(choiceSpec, hba::core::Json("Beta"), clampTest).value_or(-1.0f) ==
          Catch::Approx(1.0f));
    CHECK_FALSE(hba::core::readParamJson(choiceSpec, hba::core::Json("Missing"), clampTest).has_value());

    const TestSpec emptyChoices{.kind = TestKind::choice, .low = 0.0f, .high = 0.0f, .def = 0.0f};
    const auto emptyJson = hba::core::writeParamJson(emptyChoices, 0.0f, clampTest);
    CHECK(emptyJson.is_string());
    CHECK(emptyJson.get<std::string>().empty());
}

TEST_CASE("A renamed choice loads by its old label as by its new one, and nothing else moves", "[core][json]") {
    using hba::core::Json;
    using hba::core::Renamed;
    static constexpr std::array<Renamed, 2> kRenamed{{{"Old Beta", "Beta"}, {"Older", "Old Beta"}}};
    const TestSpec spec{.kind = TestKind::choice, .low = 0.0f, .high = 2.0f, .def = 0.0f, .choices = kChoices};

    CHECK(hba::core::readParamJson(spec, Json("Old Beta"), clampTest, kRenamed) ==
          hba::core::readParamJson(spec, Json("Beta"), clampTest, kRenamed));
    CHECK(hba::core::readParamJson(spec, Json("Old Beta"), clampTest, kRenamed).value_or(-1.0f) == 1.0f);
    CHECK(hba::core::readParamJson(spec, Json("Gamma"), clampTest, kRenamed).value_or(-1.0f) == 2.0f);
    CHECK(hba::core::readParamJson(spec, Json(2.0), clampTest, kRenamed).value_or(-1.0f) == 2.0f);
    // One step: a name renamed twice is listed by each name it had.
    CHECK_FALSE(hba::core::readParamJson(spec, Json("Older"), clampTest, kRenamed).has_value());
    // Without the product's list an old label is unknown, as before.
    CHECK_FALSE(hba::core::readParamJson(spec, Json("Old Beta"), clampTest).has_value());
    // What is written is the label as it reads now.
    CHECK(hba::core::writeParamJson(spec, 1.0f, clampTest).get<std::string>() == "Beta");

    static_assert(hba::core::renamedTo("Old Beta", kRenamed) == "Beta");
    static_assert(hba::core::renamedTo("Alpha", kRenamed) == "Alpha");
    static_assert(hba::core::renamedTo("Old Beta", {}) == "Old Beta");
}

TEST_CASE("A preset is written back with a key's old label, other keys and other labels untouched", "[core][json]") {
    using hba::core::Json;
    auto preset = Json::parse(R"({"model": "Beta", "other": "Beta", "params": {"model": "Beta", "mode": "Gamma"},
                                  "layers": [{"model": "Beta"}, {"model": "Alpha"}]})");
    CHECK(hba::core::test::restoreOldLabel(preset, "model", {"Old Beta", "Beta"}) == 3);
    CHECK(preset == Json::parse(R"({"model": "Old Beta", "other": "Beta",
                                    "params": {"model": "Old Beta", "mode": "Gamma"},
                                    "layers": [{"model": "Old Beta"}, {"model": "Alpha"}]})"));
    CHECK(hba::core::test::restoreOldLabel(preset, "model", {"Old Beta", "Beta"}) == 0);
}

TEST_CASE("A star on a renamed factory preset follows it; a star on the player's preset of that name stays",
          "[core][library]") {
    using hba::core::Renamed;
    struct Preset {
        std::string category;
        std::string name;
    };
    static constexpr std::array<Renamed, 2> kRenamed{
        {{"Snare/Old Snap", "Snare/Snap"}, {"Virus/Chili", "Digital/Chili"}}};
    const std::vector<std::string> stars{"Snare/Old Snap", "Virus/Chili", "Snare/Other"};

    const std::vector<Preset> factory{{"Snare", "Snap"}, {"Snare", "Other"}, {"Digital", "Chili"}};
    CHECK(hba::core::favouritesNow(stars, kRenamed, factory) ==
          std::vector<std::string>{"Snare/Snap", "Digital/Chili", "Snare/Other"});

    // The player keeps presets in a folder named Virus, one of them Chili: that star is theirs.
    auto withTheirs = factory;
    withTheirs.push_back({"Virus", "Chili"});
    CHECK(hba::core::favouritesNow(stars, kRenamed, withTheirs) ==
          std::vector<std::string>{"Snare/Snap", "Virus/Chili", "Snare/Other"});
    // A key only shaped like one of theirs is not theirs.
    CHECK(hba::core::favouritesNow({"Virus/Chili"}, kRenamed, std::vector<Preset>{{"Viru", "s/Chili"}}) ==
          std::vector<std::string>{"Digital/Chili"});

    const auto none = [](std::string_view) { return false; };
    const auto all = [](std::string_view) { return true; };
    CHECK(hba::core::renamedUnlessOwned("Snare/Old Snap", kRenamed, none) == "Snare/Snap");
    CHECK(hba::core::renamedUnlessOwned("Snare/Old Snap", kRenamed, all) == "Snare/Old Snap");
}

TEST_CASE("Curve JSON round-trip clamps out-of-range segment types and rejects malformed input", "[core][json]") {
    hba::dsp::Curve c{};
    c.count = 3;
    c.points[0] = {0.0f, 0.2f, 0.0f, static_cast<hba::dsp::Segment>(99)};
    c.points[1] = {0.5f, 0.8f, 0.5f, hba::dsp::Segment::hold};
    c.points[2] = {0.9f, -0.4f, -0.5f, hba::dsp::Segment::smooth};

    const auto encoded = hba::core::writeCurveJson(c);
    REQUIRE(encoded.is_array());
    REQUIRE(encoded.size() == 3);
    CHECK(encoded[0][3].get<std::string>() == "hold");
    CHECK(encoded[1][3].get<std::string>() == "hold");
    CHECK(encoded[2][3].get<std::string>() == "smooth");

    const auto decoded = hba::core::readCurveJson(encoded);
    REQUIRE(decoded.has_value());
    CHECK(decoded->count == 3);
    CHECK(decoded->points[1].y == Catch::Approx(0.8f));
    CHECK(decoded->points[1].segment == hba::dsp::Segment::hold);
    CHECK(decoded->points[2].segment == hba::dsp::Segment::smooth);

    CHECK_FALSE(hba::core::readCurveJson(hba::core::Json("invalid")).has_value());
    CHECK_FALSE(hba::core::parseCurveJson("{bad json").has_value());
    CHECK(hba::core::laneOfCurveKey("lane3Curve", 4) == 2);
    CHECK(hba::core::laneOfCurveKey("lane9Curve", 4) == -1);
}

TEST_CASE("a response map round-trips through JSON", "[core][preset][map]") {
    const auto map = hba::dsp::maps::make({{0.0f, -0.25f, 0.5f, hba::dsp::Segment::line},
                                           {0.5f, 0.75f, 0.0f, hba::dsp::Segment::smooth},
                                           {1.0f, 0.1f, 0.0f, hba::dsp::Segment::hold}});
    const auto back = hba::core::readMapJson(hba::core::writeMapJson(map));
    REQUIRE(back.has_value());
    CHECK(*back == map);
    CHECK_FALSE(hba::core::readMapJson(hba::core::Json::array()).has_value()); // an empty map is not written
    CHECK_FALSE(hba::core::readMapJson(hba::core::Json::parse(R"([[0.5, 2, 0, "warp"]])")).has_value());
}

TEST_CASE("a response map with a non-finite point is written so it reads back", "[core][preset][map]") {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    hba::dsp::MapCurve map{};
    map.count = 3;
    map.points[0] = {0.0f, nan, 0.0f, hba::dsp::Segment::line};
    map.points[1] = {0.5f, 0.5f, nan, hba::dsp::Segment::smooth};
    map.points[2] = {nan, -inf, 0.0f, hba::dsp::Segment::line};
    const auto encoded = hba::core::writeMapJson(map);
    REQUIRE(encoded.size() == 3);
    for (const auto& point : encoded)
        for (std::size_t i = 0; i < 3; ++i)
            CHECK(point[i].is_number());       // a NaN would be written as null
    CHECK(encoded[2][1].get<float>() == 0.0f); // as addMapPoint and writeCurveJson read a non-finite value
    const auto back = hba::core::readMapJson(encoded);
    REQUIRE(back.has_value());
    CHECK(back->count == 3);
}

TEST_CASE("the shape library keeps shapes, their lengths and the favourites, and reads the old file", "[core][json]") {
    hba::core::ShapeLibrary lib;
    lib.shapes.push_back({"Gate", hba::dsp::curves::square(), 0.0});
    lib.shapes.push_back({"Riser", hba::dsp::curves::rampUp(), 16.0});
    lib.favourites = {"Gates/Trance", "Yours/Riser"};
    const auto back = hba::core::parseShapeLibrary(hba::core::serialiseShapeLibrary(lib));
    CHECK(back == lib);

    // A file from before lengths and favourites: its shapes, no length, no favourites.
    const char* old =
        R"({"shapes": [{"name": "Shape 1", "points": [[0.0, 1.0, 0.0, "hold"], [0.5, -1.0, 0.0, "hold"]]}]})";
    const auto read = hba::core::parseShapeLibrary(old);
    REQUIRE(read.shapes.size() == 1);
    CHECK(read.shapes[0].quarters == 0.0);
    CHECK(read.favourites.empty());
    CHECK(hba::core::parseNamedCurves(old) == read.shapes);

    // A length that makes no sense is no length; a broken favourites list is none.
    const char* odd =
        R"({"shapes": [{"name": "X", "quarters": -4, "points": [[0.0, 0.0, 0.0, "line"]]}], "favourites": 7})";
    const auto oddRead = hba::core::parseShapeLibrary(odd);
    REQUIRE(oddRead.shapes.size() == 1);
    CHECK(oddRead.shapes[0].quarters == 0.0);
    CHECK(oddRead.favourites.empty());

    // A favourite that is not a name is skipped; the rest are kept in order.
    const auto mixed = hba::core::parseShapeLibrary(
        R"({"shapes": [], "favourites": ["Gates/Trance", 3, null, ["x"], "Yours/Riser"]})");
    CHECK(mixed.favourites == std::vector<std::string>{"Gates/Trance", "Yours/Riser"});
}

TEST_CASE("A shape length can be absent but an unreadable one makes the library display-only", "[core][json]") {
    using namespace hba::core;
    auto doc = Json::parse(R"({"shapes":[{"name":"Saved","points":[[0,1,0,"hold"]]}]})");
    REQUIRE(editableShapeLibrary(doc));
    for (const auto& length : Json::array({nullptr, "16", -4, 5000})) {
        doc["shapes"][0]["quarters"] = length;
        const auto display = readShapeLibrary(doc);
        REQUIRE(display.shapes.size() == 1);
        CHECK(display.shapes.front().quarters == 0.0);
        CHECK_FALSE(editableShapeLibrary(doc));
    }
    doc["shapes"][0]["quarters"] = 4096;
    const auto editable = editableShapeLibrary(doc);
    REQUIRE(editable);
    CHECK(editable->shapes.front().quarters == 4096.0);
}

TEST_CASE("Favourites and shapes are written whatever bytes a name has", "[core][library]") {
    const std::string kept = "B\xc3\xa4sse/Deep", damaged = "B\xe4sse/Deep", readable = "B\xef\xbf\xbdsse/Deep";
    CHECK(hba::core::parseNameList(hba::core::serialiseNameList({kept, damaged})) == std::vector{kept, readable});

    const hba::core::ShapeLibrary library{{{"R\xe4mp", hba::dsp::curves::rampUp(), 4.0}}, {damaged}};
    const auto read = hba::core::parseShapeLibrary(hba::core::serialiseShapeLibrary(library));
    REQUIRE(read.shapes.size() == 1);
    CHECK(read.shapes[0].name == "R\xef\xbf\xbdmp");
    CHECK(read.favourites == std::vector{readable});
}
