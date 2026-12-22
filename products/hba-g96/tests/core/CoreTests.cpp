// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ts/modulation.h"
#include "ts/params.h"
#include "ts/preset.h"
#include "ts/terrain.h"

#include <hba/core/preset_json.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>

using Catch::Approx;

TEST_CASE("HBAG96 parameter table fits Live 64-param budget and round-trips text & normalization", "[core]") {
    REQUIRE(ts::kAutomatableCount <= 64);
    std::set<std::string> keys;
    for (std::size_t i = 0; i < ts::kParamCount; ++i) {
        const auto& s = ts::kParams[i];
        REQUIRE(keys.insert(std::string(s.key)).second);
        const float nDef = ts::toNormalized(s, s.def);
        REQUIRE(nDef >= -1.0e-5f);
        REQUIRE(nDef <= 1.00001f);
        const float back = ts::fromNormalized(s, nDef);
        REQUIRE(back == Approx(s.def).margin(std::max(1.0e-3f, 1.0e-3f * std::abs(s.max - s.min))));

        const std::string formatted = ts::formatValue(s, s.def);
        REQUIRE(!formatted.empty());
        const auto parsed = ts::parseValue(s, formatted);
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == Approx(s.def).margin(std::max(0.05f, 0.02f * std::abs(s.max - s.min))));
    }
}

TEST_CASE("HBAG96 loads every written factory route, including wheel and aftertouch", "[core][preset][bank]") {
    std::map<std::string, int> categories;
    std::set<std::string> names;
    std::set<std::string> labels;
    std::set<std::set<ts::ModDest>> gestures;
    int files = 0;
    for (const auto& file : std::filesystem::directory_iterator(TS_PRESET_DIR)) {
        if (file.path().extension() != ".json")
            continue;
        std::ifstream in(file.path());
        const std::string json{std::istreambuf_iterator<char>(in), {}};
        std::string error;
        const auto preset = ts::parsePreset(json, &error);
        CAPTURE(file.path().filename().string(), error);
        REQUIRE(preset);
        const auto routes = hba::core::Json::parse(json).at("modMatrix");
        const auto used = std::count_if(preset->routes.begin(), preset->routes.end(),
                                        [](const ts::ModRoute& route) { return route.active(); });
        CHECK(static_cast<std::size_t>(used) == routes.size());
        CHECK(used <= ts::kModSlotCount - 8);
        CHECK(names.insert(preset->name).second);
        ++categories[preset->category];
        if (ts::FactoryOrder::categoryRank(preset->category) >= ts::FactoryOrder::categoryRank("Sound Systems")) {
            CHECK(std::any_of(preset->routes.begin(), preset->routes.end(), [](const auto& route) {
                return route.active() && route.source == ts::ModSource::mod2 && route.via == ts::ModSource::macro4;
            }));
        }
        std::set<ts::ModDest> first;
        bool shaped = false;
        for (int i = 0; i < ts::kMacroCount; ++i) {
            INFO("Macro " << i + 1);
            CHECK(preset->params[ts::macroParam(i)] == 0.0f);
            bool moves = false;
            for (const auto& route : preset->routes) {
                if (!route.active() || route.source != ts::macroSource(i) ||
                    route.dest == ts::Matrix::destFor(ts::ParamId::outputGain))
                    continue;
                moves = true;
                if (i == 0) {
                    first.insert(route.dest);
                    shaped |= route.map.count >= 3;
                }
            }
            CHECK(moves);
        }
        CHECK(shaped);
        CHECK(first.size() >= 2);
        CHECK(labels.insert(preset->macroNames.front()).second);
        CHECK(gestures.insert(first).second);
        ++files;
    }
    CHECK(files == 100);
    for (const auto* category : {"Sound Systems", "After Hours", "Toy Box", "Cathedrals"})
        CHECK(categories[category] == 10);
}

TEST_CASE("HBAG96 rejects broken preset routes while a session keeps what it can read", "[core][preset]") {
    const std::string routes = R"([{"source":"Velocity","dest":"filterCutoff","amount":-1,"via":"Unknown"}])";
    std::string error;
    CHECK_FALSE(ts::parsePreset(R"({"modMatrix":)" + routes + "}", &error));
    CHECK(error.find("route 1") != std::string::npos);
    CHECK(ts::parseRoutes(routes)[0].source == ts::ModSource::vel);
    CHECK_FALSE(ts::parsePreset(R"({"modMatrix":[{"source":"Typo","dest":"cursorX","amount":0.2}]})"));
    CHECK_FALSE(ts::parsePreset(R"({"modMatrix":[{"source":"Wheel","dest":"typo","amount":0.2}]})"));
    CHECK_FALSE(ts::parsePreset(R"({"modMatrix":[{"source":"Wheel","dest":"cursorX","amount":0.2,"map":0}]})"));
}

TEST_CASE("Preset JSON serialization round-trips parameters, routes, curves, and macro names", "[core]") {
    ts::Preset p;
    p.name = "Glacial Silk";
    p.category = "Cinema";
    p.params[ts::ParamId::cursorX] = 0.72f;
    p.params[ts::ParamId::grainMode] = static_cast<float>(ts::GrainMode::cloud);
    p.params[ts::ParamId::filterCutoff] = 1850.0f;
    p.params[ts::ParamId::haloMix] = 0.55f;
    p.macroNames[0] = "Bloom";
    p.routes[0] = ts::Matrix::route(ts::ModSource::macro1, ts::ParamId::filterCutoff, 0.45f, {}, ts::ModSource::env);
    p.routes[1] = ts::Matrix::route(ts::ModSource::orbitX, ts::ParamId::shimmer, 0.35f);

    const std::string json = ts::serializePreset(p);
    std::string err;
    const auto parsed = ts::parsePreset(json, &err);
    REQUIRE(err.empty());
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->name == "Glacial Silk");
    REQUIRE(parsed->category == "Cinema");
    REQUIRE(parsed->params[ts::ParamId::cursorX] == Approx(0.72f).margin(1e-3f));
    REQUIRE(parsed->params.choice(ts::ParamId::grainMode) == static_cast<int>(ts::GrainMode::cloud));
    REQUIRE(parsed->params[ts::ParamId::filterCutoff] == Approx(1850.0f).margin(0.5f));
    REQUIRE(parsed->macroNames[0] == "Bloom");
    REQUIRE(parsed->routes[0].source == ts::ModSource::macro1);
    REQUIRE(parsed->routes[0].via == ts::ModSource::env);
    REQUIRE(parsed->routes[1].source == ts::ModSource::orbitX);
}

TEST_CASE("All 6 built-in soundscapes analyze into valid Lloyd-relaxed Voronoi terrains", "[core]") {
    for (int i = 0; i < ts::kBuiltInSourceCount; ++i) {
        ts::Terrain terrain;
        ts::buildSoundscapeTerrain(static_cast<ts::SourceKind>(i), 48000.0, terrain, static_cast<std::uint64_t>(i + 1));
        REQUIRE(terrain.valid());
        REQUIRE(terrain.cellCount >= 32);
        REQUIRE(terrain.cellCount <= static_cast<int>(ts::kMaxCells));
        REQUIRE(terrain.globalRms > 0.05f);
        REQUIRE(terrain.medianF0Hz >= 45.0f);
        REQUIRE(terrain.medianF0Hz <= 1400.0f);

        // Every Voronoi polygon in all 3 map modes must be a valid convex polygon (>= 3 verts) inside [0, 1]^2!
        for (int c = 0; c < terrain.cellCount; ++c) {
            const auto& cell = terrain.cells[static_cast<std::size_t>(c)];
            for (int m = 0; m < static_cast<int>(ts::MapMode::count); ++m) {
                const auto& vp = cell.maps[static_cast<std::size_t>(m)];
                REQUIRE(vp.count >= 3);
                REQUIRE(vp.x >= 0.0f);
                REQUIRE(vp.x <= 1.0f);
                REQUIRE(vp.y >= 0.0f);
                REQUIRE(vp.y <= 1.0f);
            }
        }
    }
}

TEST_CASE("Pitch Lock finds low strings at the source rate across the terrain", "[core][pitch]") {
    for (double rate : {48000., 96000., 192000.}) {
        for (double hz : {50., 82.40689, 164.81378, 196., 220.}) {
            ts::Terrain terrain;
            terrain.sampleRate = rate;
            for (int i = 0; i < rate / 4.; ++i)
                terrain.left.push_back(static_cast<float>(0.8 * std::sin(hba::dsp::kTwoPi * hz * i / rate)));
            terrain.right = terrain.left;
            ts::analyzeTerrain(terrain, 1);
            CAPTURE(rate, hz, terrain.medianF0Hz);
            REQUIRE(terrain.valid());
            CHECK(std::abs(1200. * std::log2(terrain.medianF0Hz / hz)) < 2.);
            for (int i = 0; i < terrain.cellCount; ++i) {
                const auto& cell = terrain.cells[static_cast<std::size_t>(i)];
                CAPTURE(i, cell.pitchConf, cell.f0Hz);
                CHECK(cell.pitchConf > 0.95f);
                CHECK(std::abs(1200. * std::log2(cell.f0Hz / hz)) < 2.);
                CHECK(cell.periodSamples == Approx(rate / hz).epsilon(.001));
            }
        }
    }
}

TEST_CASE("HBA-G96 reads the same cutoff text in a preset and a host with either decimal separator", "[core][preset]") {
    struct NumericLocale {
        std::string original = std::setlocale(LC_NUMERIC, nullptr);
        ~NumericLocale() { std::setlocale(LC_NUMERIC, original.c_str()); }
    } restore;
    const auto& spec = ts::kParams[static_cast<std::size_t>(ts::ParamId::filterCutoff)];
    const auto check = [&] {
        CAPTURE(std::setlocale(LC_NUMERIC, nullptr));
        CHECK(ts::formatValue(spec, 2400) == "2.40 kHz");
        CHECK(ts::parseValue(spec, "2.4 kHz") == 2400.0f);
        CHECK(ts::parseValue(spec, "2,4 kHz") == 2400.0f);
        CHECK_FALSE(ts::parseValue(spec, "2,4.5 kHz"));
        for (const auto* text : {R"({"product":"hba-g96","schemaVersion":1,"params":{"filterCutoff":"2.4 kHz"}})",
                                 R"({"product":"hba-g96","schemaVersion":1,"params":{"filterCutoff":2400}})"}) {
            const auto preset = ts::parsePreset(text);
            REQUIRE(preset);
            CHECK(preset->params[ts::ParamId::filterCutoff] == 2400.0f);
        }
    };
    REQUIRE(std::setlocale(LC_NUMERIC, "C") != nullptr);
    check();
    for (const auto* name : {"de_DE.UTF-8", "German_Germany.1252", "fr_FR.UTF-8"}) {
        if (std::setlocale(LC_NUMERIC, name) && std::string_view(std::localeconv()->decimal_point) == ",") {
            check();
            return;
        }
    }
#if defined(__APPLE__) || defined(_WIN32)
    FAIL("A comma decimal locale is required to exercise preset recall");
#endif
}
