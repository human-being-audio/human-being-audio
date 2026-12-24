// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sk/preset.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

TEST_CASE("Every factory preset loads cleanly with eight named macros and free matrix slots", "[core]") {
    std::set<std::string> names;
    std::set<sk::MacroNames> layouts;
    std::set<int> reorderModes;
    bool hasZeroPhase = false;
    bool hasReverse = false;
    bool hasWarp = false;
    int count = 0;

    for (const auto& entry : std::filesystem::directory_iterator(SK_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto preset = sk::parsePreset(text.str(), &error);
        CAPTURE(entry.path().filename().string(), error);
        REQUIRE(preset.has_value());
        ++count;
        if (preset->name == "Init") {
            CHECK(preset->routes == sk::defaultRoutes());
            CHECK(preset->params == sk::Params::defaults());
            CHECK(preset->macroNames == sk::defaultMacroNames());
        }
        CHECK(names.insert(preset->name).second);
        CHECK(layouts.insert(preset->macroNames).second);
        const auto& p = preset->params;
        reorderModes.insert(p.choice(sk::ParamId::reorderMode));
        if (p[sk::ParamId::phaseScale] <= 0.15f && p[sk::ParamId::phaseScale] >= -0.05f)
            hasZeroPhase = true;
        if (p[sk::ParamId::phaseScale] < -0.5f)
            hasReverse = true;
        if (std::any_of(sk::kWarps.begin(), sk::kWarps.end(), [&](auto id) { return std::abs(p[id]) > 0.2f; }))
            hasWarp = true;

        for (int k = 0; k < sk::kMacroCount; ++k) {
            CHECK(!preset->macroNames[static_cast<std::size_t>(k)].empty());
            CHECK(preset->params[sk::macroParam(k)] == 0.0f);
            CAPTURE(k, preset->macroNames[static_cast<std::size_t>(k)]);
            const auto moved = [&](double travel) {
                auto sources = sk::restingSources(p);
                sources[static_cast<std::size_t>(sk::macroSource(k))] = travel;
                auto result = sk::Matrix::apply(p, sk::modSums(preset->routes, sources));
                // In chronological order, turning Reorder moves no events.
                if (p.choice(sk::ParamId::reorderMode) == static_cast<int>(sk::ReorderMode::chrono))
                    result[sk::ParamId::reorder] = 0.0f;
                return result;
            };
            const auto halfway = moved(0.5);
            CHECK_FALSE(moved(0.0) == halfway);
            CHECK_FALSE(halfway == moved(1.0));
        }
        const auto used = std::count_if(preset->routes.begin(), preset->routes.end(),
                                        [](const sk::ModRoute& r) { return r.active(); });
        CHECK(used <= sk::kModSlotCount - 4);
    }

    CHECK(count >= 24);
    CHECK(reorderModes.size() >= 6);
    CHECK(hasZeroPhase);
    CHECK(hasReverse);
    CHECK(hasWarp);
}

TEST_CASE("Rejects foreign preset formats", "[core]") {
    for (const auto* json :
         {R"({"version":1,"params":{"shear":0.2}})", R"({"format":"drive-braid-preset","version":1,"params":{}})"}) {
        std::string error;
        CHECK_FALSE(sk::parsePreset(json, &error));
        CHECK(error.find("Skewline") != std::string::npos);
    }
}
