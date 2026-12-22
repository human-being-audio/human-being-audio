// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rc/modulation.h"
#include "rc/modulators.h"
#include "rc/params.h"
#include "rc/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <utility>

namespace {

std::string readText(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

TEST_CASE("Hitglide parameters round-trip text formatting, note names, and normalisation", "[core]") {
    for (const auto& s : rc::kParams) {
        const float def = s.def;
        const float norm = rc::toNormalised(s, def);
        CHECK(norm >= 0.0f);
        CHECK(norm <= 1.0f);
        CHECK(rc::fromNormalised(s, norm) == Catch::Approx(def).margin(1.0e-3f));

        const std::string formatted = rc::formatValue(s, def);
        REQUIRE(!formatted.empty());
        const auto parsed = rc::parseValueText(s, formatted);
        REQUIRE(parsed.has_value());
        CHECK(*parsed == Catch::Approx(def).margin(std::max(0.05f, (s.max - s.min) * 0.01f)));
    }

    // Target note accepts note names, sharps/flats, positive/negative cent offsets, MIDI numbers, and Hz.
    const auto& noteSpec = rc::spec(rc::ParamId::targetNote);
    CHECK(rc::formatValue(noteSpec, 41.0f) == "F2");
    CHECK(rc::parseValueText(noteSpec, "F2").value() == Catch::Approx(41.0f));
    CHECK(rc::parseValueText(noteSpec, "C#3").value() == Catch::Approx(49.0f));
    CHECK(rc::parseValueText(noteSpec, "Bb1").value() == Catch::Approx(34.0f));
    CHECK(rc::formatValue(noteSpec, 29.45f) == "F1 +45c");
    CHECK(rc::parseValueText(noteSpec, "F1 +45c").value() == Catch::Approx(29.45f));
    CHECK(rc::formatValue(noteSpec, 29.70f) == "F#1 -30c");
    CHECK(rc::parseValueText(noteSpec, "F#1 -30c").value() == Catch::Approx(29.70f));
    CHECK(!rc::parseValueText(noteSpec, "F1 +-5c").has_value());
    CHECK(rc::parseValueText(noteSpec, "87.307 Hz").value() == Catch::Approx(41.0f).margin(0.02f));
    CHECK(rc::parseValueText(noteSpec, "45").value() == Catch::Approx(45.0f));

    // Internal BPM parses with and without suffix.
    const auto& bpmSpec = rc::spec(rc::ParamId::internalBpm);
    CHECK(rc::formatValue(bpmSpec, 174.0f) == "174 BPM");
    CHECK(rc::parseValueText(bpmSpec, "174 bpm").value() == Catch::Approx(174.0f));
    CHECK(rc::parseValueText(bpmSpec, "128").value() == Catch::Approx(128.0f));
}

TEST_CASE("Hitglide modulation matrix and Fusion source work cleanly", "[core]") {
    CHECK(rc::findModSource("Fusion") == rc::ModSource::fusion);
    CHECK(rc::findModSource("Fus") == rc::ModSource::fusion);
    CHECK(rc::findModSource("Mod 1") == rc::ModSource::mod1);
    CHECK(rc::findModSource("Macro 8") == rc::ModSource::macro8);
    CHECK(rc::kModSlotCount == 32);

    rc::ModRoutes routes{};
    routes[0] = rc::makeRoute(rc::ModSource::fusion, rc::ParamId::filterCutoff, 0.5f);
    rc::ModSourceValues sources{};
    sources[static_cast<std::size_t>(rc::ModSource::fusion)] = 1.0f;

    const auto sums = rc::modSums(routes, sources);
    const auto base = rc::Params::defaults();
    const auto played = rc::playedParams(base, sums);
    CHECK(played[rc::ParamId::filterCutoff] > base[rc::ParamId::filterCutoff] * 2.0f);
}

TEST_CASE("Hitglide preset JSON round-trips and validates factory presets", "[core]") {
    rc::Preset p;
    p.name = "Test Bounce";
    p.category = "IDM";
    p.params[rc::ParamId::shape] = static_cast<float>(rc::Shape::arc);
    p.params[rc::ParamId::targetNote] = 48.0f;
    p.params[rc::ParamId::curve] = -0.45f;
    p.routes = rc::defaultRoutes();
    p.routes[10] = rc::makeRoute(rc::ModSource::fusion, rc::ParamId::satDrive, 0.4f);

    const std::string json = rc::serialisePreset(p);
    std::string err;
    const auto parsed = rc::parsePreset(json, &err);
    REQUIRE(parsed.has_value());
    CHECK(err.empty());
    CHECK(parsed->name == "Test Bounce");
    CHECK(parsed->category == "IDM");
    CHECK(parsed->params[rc::ParamId::targetNote] == Catch::Approx(48.0f));
    CHECK(parsed->params[rc::ParamId::curve] == Catch::Approx(-0.45f));
    CHECK(parsed->routes[8].source == rc::ModSource::fusion);

    CHECK(!rc::parsePreset("{not json").has_value());
    CHECK(!rc::parsePreset("{\"version\": 0, \"params\": {}}").has_value());

    const std::filesystem::path dir(RC_PRESET_DIR);
    if (std::filesystem::exists(dir)) {
        for (const auto& entry : std::filesystem::directory_iterator(dir)) {
            if (entry.path().extension() != ".json")
                continue;
            std::string presetErr;
            const auto loaded = rc::parsePreset(readText(entry.path()), &presetErr);
            INFO(entry.path().filename().string() << ": " << presetErr);
            REQUIRE(loaded.has_value());
        }
    }
}

TEST_CASE("Hitglide factory files keep host order and eight playable controls per sound", "[core][presets]") {
    const std::filesystem::path dir(RC_PRESET_DIR);
    const auto bank = hba::core::snapshotFiles<rc::FactoryOrder>(dir / "init.json", rc::parsePreset);
    REQUIRE(bank.size() == 100);
    std::ifstream programs(dir / "programs.txt");
    std::set<rc::MacroNames> names;
    using Layout = std::set<std::pair<rc::ModSource, rc::ModDest>>;
    std::set<Layout> layouts;
    for (const auto& item : bank) {
        const auto& preset = item.preset;
        INFO(preset.name);
        std::string file;
        REQUIRE(std::getline(programs, file));
        CHECK(std::filesystem::path(item.file).filename() == file);
        CHECK(names.insert(preset.macroNames).second);
        std::set<rc::ModSource> played;
        Layout layout;
        int free = 0;
        bool shaped = false;
        bool movesTiming = false;
        bool bringsInMotion = false;
        for (const auto& route : preset.routes) {
            if (!route.active()) {
                ++free;
                continue;
            }
            played.insert(route.source);
            if (route.source >= rc::ModSource::macro1)
                layout.emplace(route.source, route.dest);
            if (route.source == rc::ModSource::mod2 && route.via == rc::ModSource::macro7)
                bringsInMotion = true;
            if (route.source == rc::ModSource::macro1) {
                shaped |= route.map.count > 2;
                const auto id = rc::modDestInfo(route.dest).param;
                movesTiming |= id == rc::ParamId::curve || id == rc::ParamId::apex;
            }
        }
        CHECK(layouts.insert(layout).second);
        CHECK(free >= 4);
        CHECK(shaped);
        for (int m = 0; m < rc::kMacroCount; ++m) {
            CHECK(played.contains(rc::macroSource(m)));
            CHECK(preset.params[rc::macroParam(m)] == 0.0f);
        }
        if (preset.category == "Stutter")
            CHECK(preset.params.choice(rc::ParamId::shape) == static_cast<int>(rc::Shape::stutter));
        if (preset.category == "Bass" || preset.category == "Stutter" || preset.category == "Chords" ||
            preset.category == "Throws") {
            CHECK(movesTiming);
            CHECK(bringsInMotion);
            CHECK(played.contains(rc::ModSource::wheel));
            CHECK(played.contains(rc::ModSource::pressure));
        }
    }
}
