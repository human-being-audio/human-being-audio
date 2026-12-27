// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "wk/preset.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

TEST_CASE("Every factory preset loads cleanly with eight named macros and free matrix slots", "[core]") {
    std::set<std::string> names;
    std::set<wk::MacroNames> layouts;
    std::set<int> surfaceModes;
    std::set<int> clampShapes;
    bool hasFloquet = false;
    bool hasOrbit = false;
    bool hasFreeze = false;
    int count = 0;

    for (const auto& entry : std::filesystem::directory_iterator(WK_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto preset = wk::parsePreset(text.str(), &error);
        CAPTURE(entry.path().filename().string(), error);
        REQUIRE(preset.has_value());
        ++count;
        if (preset->name == "Init") {
            CHECK(preset->routes == wk::defaultRoutes());
            CHECK(preset->params == wk::Params::defaults());
            CHECK(preset->macroNames == wk::defaultMacroNames());
        }
        CHECK(names.insert(preset->name).second);
        CHECK(layouts.insert(preset->macroNames).second);
        const auto& p = preset->params;
        surfaceModes.insert(p.choice(wk::ParamId::surfaceMode));
        clampShapes.insert(p.choice(wk::ParamId::clampShape));
        if (p[wk::ParamId::floquetDepth] > 0.2f)
            hasFloquet = true;
        if (p.choice(wk::ParamId::orbitMode) != 0)
            hasOrbit = true;
        if (p.on(wk::ParamId::freeze))
            hasFreeze = true;

        for (int k = 0; k < wk::kMacroCount; ++k) {
            CHECK(!preset->macroNames[static_cast<std::size_t>(k)].empty());
            CHECK(preset->params[wk::macroParam(k)] == 0.0f);
            CAPTURE(k, preset->macroNames[static_cast<std::size_t>(k)]);
            const auto moved = [&](double travel) {
                auto sources = wk::restingSources(p);
                sources[static_cast<std::size_t>(wk::macroSource(k))] = travel;
                return wk::Matrix::apply(p, wk::modSums(preset->routes, sources));
            };
            const auto halfway = moved(0.5);
            CHECK_FALSE(moved(0.0) == halfway);
            CHECK_FALSE(halfway == moved(1.0));
        }
        const auto used = std::count_if(preset->routes.begin(), preset->routes.end(),
                                        [](const wk::ModRoute& r) { return r.active(); });
        CHECK(used <= wk::kModSlotCount - 4);
    }

    CHECK(count >= 24);
    CHECK(surfaceModes.size() == 4);
    CHECK(clampShapes.size() == 5);
    CHECK(hasFloquet);
    CHECK(hasOrbit);
    CHECK(hasFreeze);
}

TEST_CASE("Rejects foreign preset formats", "[core]") {
    for (const auto* json :
         {R"({"version":1,"params":{"tension":0.5}})", R"({"format":"skewline-preset","version":1,"params":{}})"}) {
        std::string error;
        CHECK_FALSE(wk::parsePreset(json, &error));
        CHECK(error.find("Wakefield") != std::string::npos);
    }
}
