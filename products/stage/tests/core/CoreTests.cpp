// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "st/preset.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {
std::string read(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}
std::vector<std::filesystem::path> bank() {
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(ST_PRESET_DIR))
        if (entry.path().extension() == ".json")
            paths.push_back(entry.path());
    std::sort(paths.begin(), paths.end());
    return paths;
}
} // namespace

TEST_CASE("Every factory preset reads, and writes back byte for byte", "[preset]") {
    REQUIRE(bank().size() >= 2);
    for (const auto& path : bank()) {
        CAPTURE(path.filename().string());
        const auto text = read(path);
        std::string error;
        const auto preset = st::parsePreset(text, &error);
        CAPTURE(error);
        REQUIRE(preset);
        CHECK(st::serialisePreset(*preset) == text);
    }
}

TEST_CASE("Every factory preset moves the picture: with sound, notes or time, and with each macro", "[preset]") {
    for (const auto& path : bank()) {
        CAPTURE(path.filename().string());
        const auto preset = st::parsePreset(read(path));
        REQUIRE(preset);
        std::set<st::ParamId> moved;
        std::set<st::ModSource> macros;
        for (const auto& route : preset->routes) {
            if (route.source == st::ModSource::off || route.amount == 0.0f)
                continue;
            moved.insert(st::modDestInfo(route.dest).param);
            if (route.source >= st::ModSource::macro1)
                macros.insert(route.source);
        }
        const auto knobs = std::count_if(moved.begin(), moved.end(), [](st::ParamId id) {
            return id >= st::ParamId::knob1 && id <= st::ParamId::knob8;
        });
        CHECK(knobs >= 4);
        CHECK(macros.size() == static_cast<std::size_t>(st::kMacroCount));
    }
}

TEST_CASE("Init is what a new instance holds", "[preset]") {
    const auto preset = st::parsePreset(read(std::filesystem::path(ST_PRESET_DIR) / "init.json"));
    REQUIRE(preset);
    CHECK(preset->params == st::Params::defaults());
    CHECK(preset->routes == st::defaultRoutes());
    CHECK(preset->macroNames == st::defaultMacroNames());
}

TEST_CASE("Another product's preset, and text that is no preset, are refused with a reason", "[preset]") {
    for (const char* text : {"", "{", "[]", R"({"format": "drive-braid-preset", "version": 1, "name": "x"})"}) {
        std::string error;
        CHECK_FALSE(st::parsePreset(text, &error));
        CHECK_FALSE(error.empty());
    }
}

TEST_CASE("Middle C is the centre of Key and Pitch, and four octaves is all of either side", "[modulation]") {
    CHECK(st::keySourceValue(60.0) == 0.0);
    CHECK(st::keySourceValue(108.0) == 1.0);
    CHECK(st::keySourceValue(12.0) == -1.0);
    CHECK(st::keySourceValue(127.0) == 1.0);
}

TEST_CASE("At rest the macros play where they are set and everything heard is still", "[modulation]") {
    auto params = st::Params::defaults();
    params[st::ParamId::macro3] = 0.6f;
    st::ModSourceValues held{};
    held[static_cast<std::size_t>(st::ModSource::wheel)] = 0.4;
    held[static_cast<std::size_t>(st::ModSource::level)] = 0.9;
    const auto rest = st::restingSources(params, held);
    CHECK(rest[static_cast<std::size_t>(st::ModSource::macro3)] > 0.59);
    CHECK(rest[static_cast<std::size_t>(st::ModSource::wheel)] == 0.4);
    CHECK(rest[static_cast<std::size_t>(st::ModSource::level)] == 0.0);
}
