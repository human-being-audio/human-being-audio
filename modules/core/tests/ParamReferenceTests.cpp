// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/param_help.h>
#include <hba/core/param_math.h>
#include <hba/core/param_reference.h>
#include <hba/core/test/parameter_reference.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

enum class Kind : std::uint8_t { continuous, toggle, choice };
enum class OwnUnit : std::uint8_t { none, percent, harmonic, furlongs };

struct Spec {
    std::string_view key;
    std::string_view name;
    Kind kind = Kind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    OwnUnit unit = OwnUnit::none;
    std::span<const std::string_view> choices = {};
    bool automatable = true;
};

constexpr std::array<std::string_view, 2> kOffOn{"Off", "On"};
constexpr std::array<std::string_view, 2> kShapes{"Sine", "Saw \"bright\""};

constexpr std::array<Spec, 3> kTable{{
    {.key = "drive", .name = "Drive", .def = 0.25f, .unit = OwnUnit::percent},
    {.key = "limit", .name = "Limit", .kind = Kind::toggle, .def = 1.0f, .choices = kOffOn, .automatable = false},
    {.key = "shape", .name = "Shape", .kind = Kind::choice, .max = 1.0f, .def = 1.0f, .choices = kShapes},
}};

std::string format(const Spec& spec, float value) {
    if (spec.kind != Kind::continuous)
        return std::string(spec.choices[static_cast<std::size_t>(value)]);
    return std::to_string(static_cast<int>(value * 100.0f + 0.5f)) + " %";
}

std::string_view sectionOf(const Spec& spec, std::size_t) { return spec.key == "drive" ? "Tone" : "Output"; }

} // namespace

TEST_CASE("A parameter reference lists each parameter as the plug-in shows it", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson("example", kTable, format, sectionOf);
    CHECK(json ==
          "{\n"
          "  \"product\": \"example\",\n"
          "  \"parameters\": [\n"
          "    {\"id\": \"drive\", \"name\": \"Drive\", \"section\": \"Tone\", \"kind\": \"continuous\", "
          "\"unit\": \"%\", \"min\": \"0 %\", \"max\": \"100 %\", \"default\": \"25 %\", \"automatable\": true},\n"
          "    {\"id\": \"limit\", \"name\": \"Limit\", \"section\": \"Output\", \"kind\": \"toggle\", "
          "\"choices\": [\"Off\", \"On\"], \"default\": \"On\", \"automatable\": false},\n"
          "    {\"id\": \"shape\", \"name\": \"Shape\", \"section\": \"Output\", \"kind\": \"choice\", "
          "\"choices\": [\"Sine\", \"Saw \\\"bright\\\"\"], \"default\": \"Saw \\\"bright\\\"\", "
          "\"automatable\": true}\n"
          "  ]\n"
          "}\n");
}

TEST_CASE("A parameter added after a release is written with its version hint", "[reference]") {
    struct Hinted : Spec {
        int versionHint = 1;
    };
    std::array<Hinted, 2> table{};
    table[0].key = table[0].name = "drive";
    table[1].key = table[1].name = "width";
    table[1].versionHint = 2;
    const std::string json = hba::core::parameterReferenceJson("example", table, format, sectionOf);
    CHECK_THAT(json, Catch::Matchers::ContainsSubstring("\"default\": \"0 %\", \"automatable\": true},"));
    CHECK_THAT(json, Catch::Matchers::ContainsSubstring("\"automatable\": true, \"versionHint\": 2}"));
}

TEST_CASE("A parameter's sentence is its own or its numbered family's, and the reference writes it", "[reference]") {
    using hba::core::ParamHelp;
    CHECK(hba::core::familyKey("mod3Rate") == "mod{n}Rate");
    CHECK(hba::core::familyKey("f12Cutoff") == "f{n}Cutoff");
    CHECK(hba::core::familyKey("drive") == "drive");
    constexpr std::array<ParamHelp, 3> help{{
        {"drive", "Pushes the tone into a soft clip."},
        {"mod{n}Rate", "Sets how often the modulator repeats."},
        {"mod2Rate", "Sets the second one its own way."},
    }};
    CHECK(hba::core::describe(help, "drive") == "Pushes the tone into a soft clip.");
    CHECK(hba::core::describe(help, "mod4Rate") == "Sets how often the modulator repeats.");
    CHECK(hba::core::describe(help, "mod2Rate") == "Sets the second one its own way.");
    CHECK(hba::core::describe(help, "shape").empty());

    const auto described = [&](const Spec& s) { return hba::core::describe(help, s.key); };
    const std::string json = hba::core::parameterReferenceJson("example", kTable, format, sectionOf, described);
    CHECK_THAT(json, Catch::Matchers::ContainsSubstring(
                         "\"automatable\": true, \"description\": \"Pushes the tone into a soft clip.\"}"));
    CHECK_THAT(json, Catch::Matchers::ContainsSubstring("\"automatable\": false},"));
}

TEST_CASE("A product's sentences describe only its parameters, each once", "[reference]") {
    using hba::core::ParamHelp;
    constexpr std::array<ParamHelp, 4> help{{
        {"drive", "Pushes the tone into a soft clip."},
        {"drive", "Again."},
        {"width", "Spreads it."},
        {"shape", ""},
    }};
    const auto problems = hba::core::helpProblems(kTable, help);
    REQUIRE(problems.size() == 3);
    CHECK(problems[0] == "\"drive\" is described twice");
    CHECK(problems[1] == "\"width\" describes no parameter in the table");
    CHECK(problems[2] == "\"shape\" has an empty sentence");
    CHECK(hba::core::helpProblems(kTable, std::span<const ParamHelp>(help.data(), 1)).empty());
}

TEST_CASE("A parameter reference names units and refuses one it does not know", "[reference]") {
    CHECK(hba::core::unitName(OwnUnit::none) == "");
    CHECK(hba::core::unitName(OwnUnit::percent) == "%");
    CHECK(hba::core::unitName(OwnUnit::harmonic) == "harmonic");
    CHECK_FALSE(hba::core::unitName(OwnUnit::furlongs).has_value());
    CHECK(hba::core::unitName(hba::core::Unit::hz) == "Hz");
    CHECK(hba::core::unitName(std::string_view("bars")) == "bars");

    constexpr std::array<Spec, 1> odd{{{.key = "length", .name = "Length", .unit = OwnUnit::furlongs}}};
    CHECK_THROWS_WITH(hba::core::parameterReferenceJson("example", odd, format, sectionOf),
                      Catch::Matchers::ContainsSubstring("\"length\"") &&
                          Catch::Matchers::ContainsSubstring("unit has no name"));
    CHECK_THROWS_WITH(hba::core::parameterReferenceJson("example", kTable, format,
                                                        [](const Spec&, std::size_t) { return std::string(); }),
                      Catch::Matchers::ContainsSubstring("\"drive\": no section"));
}

TEST_CASE("A toggle whose table lists no choices shows the text of its two states", "[reference]") {
    const auto offOn = [](const Spec& spec, float value) {
        return spec.kind == Kind::continuous ? std::string("0 %") : std::string(value > 0.5f ? "On" : "Off");
    };
    constexpr std::array<Spec, 1> bare{{{.key = "link", .name = "Link", .kind = Kind::toggle}}};
    CHECK_THAT(hba::core::parameterReferenceJson("example", bare, offOn, sectionOf),
               Catch::Matchers::ContainsSubstring("\"choices\": [\"Off\", \"On\"], \"default\": \"Off\""));
    constexpr std::array<Spec, 1> empty{{{.key = "mode", .name = "Mode", .kind = Kind::choice}}};
    CHECK_THROWS_WITH(hba::core::parameterReferenceJson("example", empty, offOn, sectionOf),
                      Catch::Matchers::ContainsSubstring("\"mode\": a choice with no choices"));
}

TEST_CASE("A host's float round trip leaves each parameter's text as it was", "[reference]") {
    // An output gain of -24..+12 dB: 0 dB sits at 2/3, which float cannot hold, so a host returns 7.2e-7 dB.
    constexpr std::array<Spec, 1> gain{{{.key = "outputGain", .name = "Output", .min = -24.0f, .max = 12.0f}}};
    // The conversions a product's table uses: they work in double, so the noise is the same on every compiler.
    const auto toNormalised = [](const Spec& s, float v) {
        return hba::core::toNormalisedLogSkew(v, s.min, s.max, 0.0f, 1.0f, true);
    };
    const auto fromNormalised = [](const Spec& s, float n) {
        return hba::core::fromNormalisedLogSkew(n, s.min, s.max, 0.0f, 1.0f, true);
    };
    const hba::core::ValueStyle dB{hba::core::Unit::dB, true};
    const auto parse = [&dB](const Spec&, const std::string& text) -> std::optional<float> {
        if (const auto v = hba::core::parseValueText(text, dB))
            return static_cast<float>(*v);
        return std::nullopt;
    };
    const auto raw = [&dB](const Spec&, float v) { return hba::core::formatValueText(v, dB); };
    const auto problems = hba::core::roundTripTextProblems(gain, toNormalised, fromNormalised, raw, parse);
    REQUIRE_FALSE(problems.empty());
    CHECK_THAT(problems.front(), Catch::Matchers::ContainsSubstring("\"outputGain\"") &&
                                     Catch::Matchers::ContainsSubstring("reads \"+0.0 dB\"") &&
                                     Catch::Matchers::ContainsSubstring("withoutRoundTripNoise"));

    const auto settled = [&dB](const Spec& s, float v) {
        return hba::core::formatValueText(hba::core::withoutRoundTripNoise(v, s.min, s.max), dB);
    };
    CHECK(hba::core::roundTripTextProblems(gain, toNormalised, fromNormalised, settled, parse).empty());
}

TEST_CASE("A stale parameter reference says how to regenerate it, and CR LF still matches", "[reference]") {
    const auto path = (std::filesystem::temp_directory_path() / "hba-parameter-reference-test.json").string();
    const std::string json = "{\n  \"product\": \"example\"\n}\n";
    {
        std::ofstream(path, std::ios::binary) << "{\r\n  \"product\": \"example\"\r\n}\r\n";
    }
    CHECK(hba::core::test::checkParameterReference(path, "example", json).empty());
    {
        std::ofstream(path, std::ios::binary) << "{}\n";
    }
    const std::string stale = hba::core::test::checkParameterReference(path, "example", json);
    CHECK_THAT(stale, Catch::Matchers::ContainsSubstring("products/example/docs/parameters.json") &&
                          Catch::Matchers::ContainsSubstring("factory/manuals/parameters.py example") &&
                          Catch::Matchers::ContainsSubstring("HBA_WRITE_PARAMETER_REFERENCE=1"));
    std::filesystem::remove(path);
    CHECK_FALSE(hba::core::test::checkParameterReference(path, "example", json).empty());
}

TEST_CASE("A preset's number outside its parameter's range is named with the value that plays", "[reference]") {
    const auto folder = std::filesystem::temp_directory_path() / "hba-preset-ranges";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const auto write = [&folder](const char* name, std::string_view json) { std::ofstream(folder / name) << json; };
    write("flat.json", R"({"name": "Flat", "drive": 1.25, "limit": 7, "shape": 9})");
    write("nested.json", R"({"version": 3, "params": {"drive": -0.5}})");
    write("fine.json", R"({"params": {"drive": 1.0, "unknown": 40}})");
    write("programs.txt", "flat");
    auto problems = hba::core::test::presetRangeProblems(std::span<const Spec>(kTable), folder);
    std::ranges::sort(problems);
    CHECK(problems == std::vector<std::string>{"flat.json: drive is 1.25 and plays at 1.0",
                                               "nested.json: drive is -0.5 and plays at 0.0"});
    std::filesystem::remove_all(folder);
}
