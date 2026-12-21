// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The factory presets, checked against the factory patterns they are built from (tools/build_presets.py).
#include "cl/groove_json.h"
#include "cl/preset.h"

#include <catch2/catch_test_macros.hpp>
#include <hba/core/preset_json.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace cl;

namespace {

std::string slurp(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

std::map<std::string, Preset> loadPresets() {
    std::map<std::string, Preset> presets;
    for (const auto& entry : std::filesystem::directory_iterator(CL_PRESETS_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::string error;
        const auto preset = parsePreset(slurp(entry.path()), &error);
        INFO(entry.path().filename().string() << ": " << error);
        REQUIRE(preset.has_value());
        REQUIRE(!preset->name.empty());
        REQUIRE(presets.emplace(preset->name, *preset).second); // names are unique
    }
    return presets;
}

struct LibraryPattern {
    std::string name;
    std::string category;
    Pattern pattern;
};

std::vector<LibraryPattern> loadPatterns() {
    std::vector<LibraryPattern> patterns;
    for (const auto& entry : std::filesystem::directory_iterator(CL_PATTERNS_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        const std::string text = slurp(entry.path());
        std::string error;
        LibraryPattern p;
        const auto pattern = parsePattern(text, &error, &p.name);
        INFO(entry.path().filename().string() << ": " << error);
        REQUIRE(pattern.has_value());
        p.pattern = *pattern;
        p.category = hba::core::Json::parse(text, nullptr, false).value("category", std::string{});
        patterns.push_back(std::move(p));
    }
    return patterns;
}

// The library pattern a scene plays, or nullptr when the scene matches none.
const LibraryPattern* findPattern(const std::vector<LibraryPattern>& library, const Pattern& scene) {
    for (const auto& p : library) {
        if (p.pattern == scene)
            return &p;
    }
    return nullptr;
}

bool isSlicer(const Preset& preset) { return preset.category == "MIDI Slicer"; }

} // namespace

TEST_CASE("The Cutline bank covers drum, performance and MIDI slicer categories", "[presets]") {
    const auto presets = loadPresets();
    CHECK(presets.size() == 100);
    const std::set<std::string> categories{
        "Drum & Bass", "Halftime",    "Jungle",          "Breaks",      "Club",   "Bass Music",
        "Strike Body", "MIDI Slicer", "Call & Response", "Turnarounds", "Minimal"};
    std::map<std::string, int> perCategory;
    for (const auto& [name, preset] : presets) {
        INFO(name);
        CHECK(categories.count(preset.category) == 1);
        ++perCategory[preset.category];
    }
    CHECK(perCategory["MIDI Slicer"] == 19);
    CHECK(perCategory["Call & Response"] == 12);
    CHECK(perCategory["Turnarounds"] == 12);
    CHECK(perCategory["Minimal"] == 8);
    CHECK(perCategory["Strike Body"] == 4);
}

TEST_CASE("Every drum preset fills all four scenes from the pattern library, with Fill off", "[presets]") {
    const auto presets = loadPresets();
    const auto library = loadPatterns();
    const Params defaults;
    int drum = 0;
    for (const auto& [name, preset] : presets) {
        INFO(name);
        CHECK(preset.params.choice(ParamId::fillEvery) == 0); // fills are off by default, factory included
        CHECK(preset.params[ParamId::density] == defaults[ParamId::density]);
        CHECK(preset.bank.slicerLength == 16);
        CHECK(preset.bank.slicerSteps[0].on());
        if (isSlicer(preset))
            continue;
        ++drum;
        const auto& main = preset.bank.scenes.front();
        if (preset.category == "Call & Response")
            CHECK(patternBars(main) == 2);
        if (preset.category == "Turnarounds")
            CHECK(patternBars(main) == 1);
        const bool strikeBody = preset.category == "Strike Body";
        CHECK(preset.params.choice(ParamId::noteMap) ==
              static_cast<int>(strikeBody ? NoteMap::strikeBody : NoteMap::liveRack));
        for (std::size_t scene = 0; scene < preset.bank.scenes.size(); ++scene) {
            INFO("scene " << static_cast<char>('A' + scene));
            CHECK(!(preset.bank.scenes[scene] == Pattern{}));
            const LibraryPattern* source = findPattern(library, preset.bank.scenes[scene]);
            REQUIRE(source != nullptr);
            // Strike Body presets play only the patterns written for one Strike Body voice, and only they do.
            CHECK((source->category == "Strike Body") == strikeBody);
        }
    }
    CHECK(drum == 81);
}

TEST_CASE("Every library pattern is played by a factory preset", "[presets]") {
    const auto presets = loadPresets();
    const auto library = loadPatterns();
    CHECK(library.size() == 120);
    std::set<std::string> played;
    for (const auto& [name, preset] : presets) {
        for (const auto& scene : preset.bank.scenes) {
            if (const LibraryPattern* source = findPattern(library, scene))
                played.insert(source->name);
        }
    }
    for (const auto& p : library) {
        INFO(p.name);
        CHECK(played.count(p.name) == 1);
    }
}

TEST_CASE("The slicer presets start in MIDI Slicer mode with a gate and a pattern", "[presets]") {
    const auto presets = loadPresets();
    const auto library = loadPatterns();
    for (const char* original :
         {"Slicer: UKG Chord Stabs", "Slicer: Liquid Strum", "Slicer: Break Arp", "Slicer: Neuro Bass + Stab",
          "Slicer: Live Clip Re-Slicer", "Slicer: Steppers Bass", "Slicer: Half-Step Chops"}) {
        INFO(original);
        REQUIRE(presets.count(original) == 1);
        CHECK(isSlicer(presets.at(original)));
    }
    for (const auto& [name, preset] : presets) {
        if (!isSlicer(preset))
            continue;
        INFO(name);
        CHECK(preset.params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::slicer));
        CHECK(preset.bank.slicerSteps[0].on());
        CHECK(findPattern(library, preset.bank.scenes[0]) != nullptr);
        CHECK(preset.bank.scenes[0].lanes[0].steps[0].on()); // a kick on beat 1 for Bass / Stab to follow
    }
    CHECK(presets.at("Slicer: Neuro Bass + Stab").params.choice(ParamId::slicerStyle) ==
          static_cast<int>(SlicerStyle::bassStab));
    CHECK(presets.at("Slicer: UKG Chord Stabs").params[ParamId::swing] > 0.3f);
}

TEST_CASE("Each preset has its own first gesture, eight playable macros and four free routes", "[presets]") {
    const auto presets = loadPresets();
    std::set<std::set<ModDest>> gestures;
    std::set<MacroNames> labels;
    for (const auto& [name, preset] : presets) {
        INFO(name);
        const auto used = std::count_if(preset.routes.begin(), preset.routes.end(),
                                        [](const ModRoute& route) { return route.active(); });
        CHECK(used <= kModSlotCount - 4);
        std::set<ModDest> first;
        for (const ModRoute& route : preset.routes)
            if (route.active() && route.source == macroSource(0))
                first.insert(route.dest);
        CHECK(first.size() >= 2);
        CHECK(gestures.insert(first).second);
        CHECK(labels.insert(preset.macroNames).second);
        for (int k = 0; k < kMacroCount; ++k) {
            INFO("macro " << k + 1);
            CHECK(!preset.macroNames[static_cast<std::size_t>(k)].empty());
            CHECK(preset.params[macroParam(k)] == 0.0f);
            CHECK(std::any_of(preset.routes.begin(), preset.routes.end(),
                              [k](const ModRoute& route) { return route.active() && route.source == macroSource(k); }));
        }
    }
}

// At rest the matrix moves nothing (a Motion modulator a macro opens rests at depth 0), so every preset plays exactly
// as built; each macro turned up moves something somewhere in the phrase.
TEST_CASE("Factory presets play as built with their macros at rest, and every macro moves the groove", "[presets]") {
    const auto presets = loadPresets();
    constexpr std::array<double, 7> kAt{0.0, 1.0, 2.5, 5.0, 9.0, 17.0, 26.0}; // quarter notes into the phrase
    const auto movesAt = [](const Preset& preset, const Params& params, double ppq) {
        ModReading reading;
        readModulation(params, preset.routes, preset.curves, ppq, {}, reading);
        return !(reading.played == params);
    };
    for (const auto& [name, preset] : presets) {
        INFO(name);
        for (const double ppq : kAt)
            CHECK(!movesAt(preset, preset.params, ppq));
        for (int k = 0; k < kMacroCount; ++k) {
            INFO("macro " << k + 1);
            Params up = preset.params;
            up[macroParam(k)] = 1.0f;
            CHECK(std::any_of(kAt.begin(), kAt.end(), [&](double ppq) { return movesAt(preset, up, ppq); }));
        }
    }
}
