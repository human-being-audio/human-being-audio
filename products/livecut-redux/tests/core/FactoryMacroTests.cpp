// SPDX-License-Identifier: GPL-3.0-or-later
// Every factory preset ships its own eight macros (tools/assign_macros.py writes them): each named, each moving
// something, all resting at 0 so the preset plays as designed, and leaving the player three matrix slots.
#include "lc/modulation.h"
#include "lc/params.h"
#include "lc/preset.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::vector<std::filesystem::path> factoryPresets() {
    std::vector<std::filesystem::path> out;
    for (const auto& entry : std::filesystem::directory_iterator(LC_FACTORY_PRESET_DIR))
        if (entry.path().extension() == ".json")
            out.push_back(entry.path());
    std::sort(out.begin(), out.end());
    return out;
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

// One capitalised word of at most nine letters, as the macro bar shows it.
bool macroName(const std::string& name) {
    return !name.empty() && name.size() <= 9 && std::isupper(static_cast<unsigned char>(name.front())) != 0 &&
           std::all_of(name.begin(), name.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)); });
}

} // namespace

TEST_CASE("Every factory preset carries eight named macros, each routed, resting at 0, with three slots free",
          "[presets]") {
    const auto files = factoryPresets();
    REQUIRE(!files.empty());
    for (const auto& file : files) {
        INFO(file.filename().string());
        std::string error;
        const auto preset = lc::parsePresetJson(readFile(file), &error);
        INFO(error);
        REQUIRE(preset.has_value());

        for (const auto& name : preset->macroNames) {
            INFO("macro name \"" << name << "\"");
            CHECK(macroName(name));
        }

        const auto active = static_cast<int>(std::count_if(preset->routes.begin(), preset->routes.end(),
                                                           [](const lc::ModRoute& r) { return r.active(); }));
        CHECK(active <= lc::kModSlotCount - lc::kFreeSlotsInFactoryPresets);

        for (int k = 0; k < lc::kMacroCount; ++k) {
            INFO("macro " << k + 1);
            CHECK(preset->params[lc::macroParam(k)] == 0.0f);
            const auto source = lc::macroSource(k);
            CHECK(std::any_of(preset->routes.begin(), preset->routes.end(),
                              [source](const lc::ModRoute& r) { return r.active() && r.source == source; }));
        }
    }
}
