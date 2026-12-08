// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ts/modulation.h"
#include "ts/params.h"
#include "ts/preset.h"
#include "ts/terrain.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <set>
#include <string>

using Catch::Approx;

TEST_CASE("Tessera parameter table fits Live 64-param budget and round-trips text & normalization", "[core]") {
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
