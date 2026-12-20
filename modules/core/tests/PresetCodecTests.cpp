// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "hba/core/modulation.h"
#include "hba/core/preset_codec.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {
enum class Kind { continuous, choice, toggle };
enum class Id { drive, mode, gate, count };
enum class Source { off, lfo, macro, count };
enum class Dest { drive, count };

struct Spec {
    std::string_view key;
    Kind kind = Kind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    std::span<const std::string_view> choices{};
};

constexpr std::array<std::string_view, 2> kModes{"Soft", "Hard"};
constexpr std::array<Spec, 3> kSpecs{{
    {.key = "drive", .def = 0.5f},
    {.key = "mode", .kind = Kind::choice, .max = 1.0f, .choices = kModes},
    {.key = "gate", .kind = Kind::toggle},
}};

struct Params {
    std::array<float, 3> values{0.5f, 0.0f, 0.0f};
    float& operator[](Id id) { return values[static_cast<std::size_t>(id)]; }
    float operator[](Id id) const { return values[static_cast<std::size_t>(id)]; }
};

using Route = hba::core::ModRoute<Source, Dest>;
using Routes = std::array<Route, 4>;
using Names = std::array<std::string, 8>;

struct Preset {
    std::string name;
    std::string category;
    Params params;
    Routes routes{};
    Names macroNames{};
    std::array<hba::dsp::Curve, 2> curves{};
};

template <hba::core::Floats F, hba::core::Via V> struct Format {
    static constexpr const auto& kParams = kSpecs;
    static constexpr int kIndent = 2;
    static constexpr auto kFloats = F;
    static constexpr auto kVia = V;
    static constexpr std::string_view kFormat = "test-preset";
    static constexpr int kVersion = 2;
    static constexpr std::string_view kOlder = "too old";
    static constexpr std::string_view kCategory = "General";

    static bool carries(Id id) { return id != Id::gate; }
    static std::optional<Id> findParam(std::string_view key) {
        for (std::size_t i = 0; i < kSpecs.size(); ++i)
            if (kSpecs[i].key == key)
                return static_cast<Id>(i);
        return std::nullopt;
    }
    static float clamp(const Spec& s, float value) { return std::clamp(value, s.min, s.max); }
    static std::optional<Source> findSource(std::string_view name) {
        if (name == "LFO")
            return Source::lfo;
        if (name == "Macro")
            return Source::macro;
        return std::nullopt;
    }
    static std::string_view sourceName(Source s) { return s == Source::lfo ? "LFO" : "Macro"; }
    static std::optional<Dest> findDest(std::string_view key) {
        return key == "drive" ? std::optional<Dest>(Dest::drive) : std::nullopt;
    }
    static std::string_view destKey(Dest) { return "drive"; }
    static std::string curveKey(int mod) { return "mod" + std::to_string(mod + 1) + "Curve"; }
    static bool playsCurve(const Params& params, int mod) { return mod == 0 && params[Id::gate] > 0.5f; }
};

using Shortest = hba::core::PresetCodec<Format<hba::core::Floats::shortest, hba::core::Via::read>>;
using Widened = hba::core::PresetCodec<Format<hba::core::Floats::widened, hba::core::Via::ignored>>;

Preset example() {
    Preset preset;
    preset.name = "Grit";
    preset.category = "Bass";
    preset.params[Id::drive] = 0.72f;
    preset.params[Id::mode] = 1.0f;
    preset.params[Id::gate] = 1.0f;
    preset.routes[0] = Route{.source = Source::lfo, .dest = Dest::drive, .amount = 0.3f, .via = Source::macro};
    preset.macroNames[0] = "Bite";
    preset.curves[0] = hba::dsp::curves::rampUp();
    return preset;
}
} // namespace

TEST_CASE("cleanFloat writes the shortest decimal that reads back as the same float", "[core][preset]") {
    CHECK(hba::core::cleanFloat(0.72f) == 0.72);
    CHECK(hba::core::cleanFloat(1.0f / 3.0f) == 0.33333334);
    CHECK(hba::core::cleanFloat(std::numeric_limits<float>::infinity()) == 0.0);
}

TEST_CASE("The studio layout writes its keys in one order and reads them back", "[core][preset]") {
    const auto text = Shortest::serialise(example());
    CHECK(text.starts_with("{\n"
                           "  \"format\": \"test-preset\",\n"
                           "  \"version\": 2,\n"
                           "  \"name\": \"Grit\",\n"
                           "  \"category\": \"Bass\",\n"
                           "  \"params\": {\n"
                           "    \"drive\": 0.72,\n"
                           "    \"mode\": \"Hard\"\n"
                           "  },\n"));
    CHECK(text.find("\"amount\": 0.3,\n      \"via\": \"Macro\"") != std::string::npos);
    CHECK(text.find("0.9999,") != std::string::npos); // the curve's points are cleaned too
    std::vector<std::string> keys;
    const auto parsed = hba::core::Json::parse(text);
    for (const auto& [key, value] : parsed.items())
        keys.push_back(key);
    CHECK(keys == std::vector<std::string>{"format", "version", "name", "category", "params", "macroNames", "modMatrix",
                                           "mod1Curve"});

    std::string error;
    const auto back = Shortest::parse<Preset>(text, &error);
    REQUIRE(back.has_value());
    CHECK(back->params[Id::drive] == 0.72f);
    CHECK(back->params[Id::mode] == 1.0f);
    CHECK(back->params[Id::gate] == 0.0f); // the session's, not the preset's
    CHECK(back->routes[0].via == Source::macro);
    CHECK(back->macroNames[0] == "Bite");
    CHECK(back->curves[0] == hba::dsp::curves::rampUp());
}

TEST_CASE("A studio preset is refused for what it cannot read and tolerates what another version wrote",
          "[core][preset]") {
    std::string error;
    CHECK_FALSE(Shortest::parse<Preset>(R"({"version": 1, "params": {}})", &error));
    CHECK(error == "too old");
    CHECK_FALSE(Shortest::parse<Preset>("[1]", &error));
    CHECK(error == "preset is not a JSON object");
    CHECK_FALSE(Shortest::parse<Preset>(R"({"version": 2, "params": {"drive": "loud"}})", &error));
    CHECK(error == "bad value for \"drive\"");

    const auto skipped = Shortest::parse<Preset>(R"({"version": 2, "params": {"later": 1}})", &error);
    REQUIRE(skipped.has_value());
    CHECK(skipped->category == "General");

    // Routes of its own and no names: the names that came with other routes do not describe these.
    const auto unnamed = Shortest::parse<Preset>(R"({"version": 2, "params": {}, "modMatrix": []})", &error);
    REQUIRE(unnamed.has_value());
    CHECK(unnamed->macroNames == Names{});
}

TEST_CASE("A flat preset refuses a key it does not know", "[core][preset]") {
    Preset preset;
    std::string error;
    CHECK(Widened::readFlat("drive", hba::core::Json(0.25), preset, &error));
    CHECK(preset.params[Id::drive] == 0.25f);
    CHECK_FALSE(Widened::readFlat("later", hba::core::Json(1), preset, &error));
    CHECK(error == "unknown parameter \"later\"");
    CHECK_FALSE(Widened::readFlat("name", hba::core::Json(3), preset, &error));
    CHECK(error == "\"name\" must be a string");
}

TEST_CASE("A product that ignores a route's second source neither reads nor writes it", "[core][preset]") {
    const auto routes = Widened::writeRoutes(example().routes, false);
    REQUIRE(routes.size() == 1);
    CHECK_FALSE(routes[0].contains("via"));
    CHECK(routes[0]["amount"].get<double>() == static_cast<double>(0.3f)); // widened, not cleaned

    const auto read = Widened::readRoute<Route>(
        hba::core::Json{{"source", "LFO"}, {"dest", "drive"}, {"amount", 0.5}, {"via", "Macro"}}, true);
    REQUIRE(read.has_value());
    CHECK(read->via == Source::off);
}

TEST_CASE("A session's routes keep their slots and fall back when the list is unreadable", "[core][preset]") {
    Routes fallback{};
    fallback[3] = Route{.source = Source::macro, .dest = Dest::drive, .amount = 1.0f};
    CHECK(Shortest::parseRoutes("not json", fallback)[3].source == Source::macro);

    Routes routes{};
    routes[2] = Route{.source = Source::lfo, .dest = Dest::drive, .amount = -0.5f};
    const auto back = Shortest::parseRoutes(Shortest::serialiseRoutes(routes), fallback);
    CHECK(back[2] == routes[2]);
    CHECK_FALSE(back[3].active());
}

namespace {
template <hba::core::Floats F> struct SchemaFormat {
    static constexpr const auto& kParams = kSpecs;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = F;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kProduct = "sample";
    static constexpr int kSchemaVersion = 2;
    static constexpr std::string_view kDisplayName = "Sample";

    static int schemaVersion(const Preset& preset) { return preset.params[Id::mode] < 0.5f ? 1 : 2; }
    static bool checkSchema(int version, const hba::core::Json& root, std::string* error) {
        if (version != 2)
            return true;
        const auto params = root.find("params");
        if (params != root.end() && hba::core::jsonStringOr(*params, "mode") == "Hard")
            return true;
        hba::core::setPresetError(error, "missing v2 mode");
        return false;
    }
    static bool carries(Id id) { return id != Id::gate; }
    static bool carries(const Params& params, Id id) {
        return id != Id::gate && !(id == Id::mode && params[Id::mode] < 0.5f);
    }
    static std::optional<Id> findParam(std::string_view key) { return Format<F, hba::core::Via::read>::findParam(key); }
    static float clamp(const Spec& s, float value) { return std::clamp(value, s.min, s.max); }
    static std::optional<Source> findSource(std::string_view name) {
        return Format<F, hba::core::Via::read>::findSource(name);
    }
    static std::string_view sourceName(Source s) { return Format<F, hba::core::Via::read>::sourceName(s); }
    static std::optional<Dest> findDest(std::string_view key) { return Format<F, hba::core::Via::read>::findDest(key); }
    static std::string_view destKey(Dest d) { return Format<F, hba::core::Via::read>::destKey(d); }
    static std::string curveKey(int lane) { return hba::core::curveKey(lane); }
};

using Fixed4 = hba::core::PresetCodec<SchemaFormat<hba::core::Floats::fixed4>>;
using Fixed6 = hba::core::PresetCodec<SchemaFormat<hba::core::Floats::fixed6>>;
} // namespace

TEST_CASE("The schema layout writes schemaVersion, product, fixed decimals and a curves object", "[core][preset]") {
    Preset preset = example();
    preset.params[Id::drive] = 1.0f / 3.0f;
    preset.routes[0].map = hba::dsp::maps::make({{0.0f, 0.0f}, {1.0f, 1.0f}});
    const auto text4 = Fixed4::serialiseSchema(preset);
    const auto parsed4 = hba::core::Json::parse(text4);
    CHECK(parsed4["schemaVersion"] == 2);
    CHECK(parsed4["product"] == "sample");
    CHECK(parsed4["params"]["drive"] == 0.3333);
    CHECK(parsed4["curves"].contains("lane1Curve"));
    CHECK(parsed4["curves"].contains("lane2Curve"));
    // Schema route keys write "via" before "map".
    CHECK(text4.find("\"via\": \"Macro\"") < text4.find("\"map\": ["));

    const auto text6 = Fixed6::serialiseSchema(preset);
    CHECK(hba::core::Json::parse(text6)["params"]["drive"] == 0.333333);

    // Write-time schemaVersion & carries(params, id) drop v2-only fields for v1 patches.
    Preset v1 = preset;
    v1.params[Id::mode] = 0.0f;
    const auto parsedV1 = hba::core::Json::parse(Fixed4::serialiseSchema(v1));
    CHECK(parsedV1["schemaVersion"] == 1);
    CHECK_FALSE(parsedV1["params"].contains("mode"));

    std::string error;
    const auto back = Fixed4::parseSchema<Preset>(text4, &error);
    REQUIRE(back.has_value());
    CHECK(back->name == "Grit");
    CHECK(back->params[Id::drive] == 0.3333f);
    CHECK(back->routes[0].via == Source::macro);
    CHECK(back->curves[0] == preset.curves[0]);

    CHECK_FALSE(Fixed4::parseSchema<Preset>(R"({"product":"other"})", &error));
    CHECK(error == "preset belongs to another product: other");
    CHECK_FALSE(Fixed4::parseSchema<Preset>(R"({"schemaVersion":3})", &error));
    CHECK(error == "preset requires a newer version of Sample");
    CHECK_FALSE(Fixed4::parseSchema<Preset>(R"({"schemaVersion":2,"params":{}})", &error));
    CHECK(error == "missing v2 mode");
    CHECK_FALSE(Fixed4::parseSchema<Preset>(
        R"({"modMatrix":[{"source":"LFO","dest":"drive","amount":0.5,"via":"Bad"}]})", &error));
}

TEST_CASE("Schema session routes preserve empty slots as null and keep readable fields", "[core][preset]") {
    Routes routes{};
    routes[2] = Route{.source = Source::lfo, .dest = Dest::drive, .amount = 0.33334f, .via = Source::macro};
    const auto text = Fixed4::serialiseSchemaRoutes(routes);
    const auto arr = hba::core::Json::parse(text);
    REQUIRE(arr.is_array());
    REQUIRE(arr.size() == 4);
    CHECK(arr[0].is_null());
    CHECK(arr[2]["amount"] == 0.3333);
    const auto back = Fixed4::parseSchemaRoutes<Routes>(text);
    CHECK(back[2].source == Source::lfo);
    CHECK(back[2].via == Source::macro);
    CHECK(back[2].amount == 0.3333f);

    // Lenient session parse keeps route when via is unknown, and ignores non-array input.
    const auto kept =
        Fixed4::parseSchemaRoutes<Routes>(R"([{"source":"LFO","dest":"drive","amount":0.5,"via":"Unknown"}])");
    CHECK(kept[0].source == Source::lfo);
    CHECK(kept[0].via == Source::off);
    CHECK(Fixed4::parseSchemaRoutes<Routes>("not json") == Routes{});

    // Non-empty macro names preserve defaults for empty slots.
    Names defaults{"M1", "M2", "M3", "M4", "M5", "M6", "M7", "M8"};
    const auto names = Fixed4::parseNonEmptyNames(R"(["Air","","Depth"])", defaults);
    REQUIRE(names.has_value());
    CHECK((*names)[0] == "Air");
    CHECK((*names)[1] == "M2");
    CHECK((*names)[2] == "Depth");
    CHECK_FALSE(Fixed4::parseNonEmptyNames("{}", defaults).has_value());
}

TEST_CASE("Schema presets need playable content even when the legacy file has no product tag", "[core][preset]") {
    std::string error;
    for (const auto* text :
         {R"({"title":"Shopping","items":["eggs","milk"]})", R"({"name":"Glass","format":2,"poles":[0.5,0.25]})",
          R"({"product":"sample","params":{}})", R"({"params":{"foreign":1}})", R"({"params":{"drive":null}})",
          R"({"product":false,"params":{"drive":0.3}})"}) {
        CAPTURE(text);
        error.clear();
        CHECK_FALSE(Fixed4::parseSchema<Preset>(text, &error));
        CHECK_FALSE(error.empty());
    }
    const auto legacy = Fixed4::parseSchema<Preset>(R"({"params":{"drive":0.25,"future":1}})", &error);
    REQUIRE(legacy);
    CHECK(legacy->params[Id::drive] == 0.25f);
    CHECK_FALSE(Fixed4::parseSchema<Preset>(R"({"modMatrix":[],"curves":{}})", &error));
    CHECK(Fixed4::parseSchema<Preset>(R"({"modMatrix":[{"source":"LFO","dest":"drive","amount":0.5}]})", &error));
    CHECK(Fixed4::parseSchema<Preset>(R"({"curves":{"lane1Curve":[[0,1,0,"hold"]]}})", &error));
}
