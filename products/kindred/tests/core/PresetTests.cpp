// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/preset.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

namespace {
kd::Preset savedKit() {
    kd::Preset p;
    p.name = "Night Shift";
    p.category = "Saved";
    p.params.set(kd::ParamId::pad3Tune, -5.f);
    p.params.set(kd::ParamId::swing, .4f);
    p.macroNames[0] = "Lower";
    p.routes[14] = kd::Matrix::route(kd::ModSource::vel, kd::ParamId::pad2Level, .5f);
    p.kit.pads[0] = {std::string(64, 'a'), std::string(64, 'b'), "Kick 09", true, false};
    p.kit.pads[7] = {std::string(64, 'c'), {}, "Bass C2", false, false};
    p.kit.labels[7] = 7;
    p.kit.pads[8].fill = true;
    p.kit.labels[8] = 12;
    p.kit.beat.chain = kd::Chain::aaab;
    p.kit.beat.patterns[1].steps[4][3] = 99;
    return p;
}
} // namespace

TEST_CASE("A kit writes and reads back as itself, its pads, labels, beat and matrix included", "[preset]") {
    const auto kit = savedKit();
    const auto text = kd::serialisePreset(kit);
    std::string error;
    const auto read = kd::parsePreset(text, &error);
    INFO(error);
    REQUIRE(read);
    CHECK(read->name == kit.name);
    CHECK(read->category == kit.category);
    CHECK(read->params == kit.params);
    CHECK(read->routes == kit.routes);
    CHECK(read->macroNames == kit.macroNames);
    CHECK(read->kit == kit.kit);
    CHECK(kd::serialisePreset(*read) == text);

    const auto session = kd::parseKit(kd::serialiseKit(kit.kit));
    REQUIRE(session);
    CHECK(*session == kit.kit);
}

TEST_CASE("A kit leaves out each pad's output, and one that names an output still loads", "[preset]") {
    auto kit = savedKit();
    for (int pad = 0; pad < kd::kPadCount; ++pad)
        kit.params[kd::padParam(pad, kd::PadField::output)] = static_cast<float>(pad + 1);
    auto text = kd::serialisePreset(kit);
    CHECK(text.find("Output\"") == std::string::npos);
    const std::string_view before = "\"pad3Tune\"";
    text.insert(text.find(before), "\"pad1Output\": \"Snare\", ");
    std::string error;
    const auto named = kd::parsePreset(text, &error);
    INFO(error);
    REQUIRE(named);
    CHECK(named->params[kd::ParamId::pad3Tune] == -5.f);
}

TEST_CASE("A kit that breaks its document's rules is refused with the reason", "[preset]") {
    auto text = kd::serialisePreset(savedKit());
    const auto refuse = [](std::string json, std::string_view why) {
        std::string error;
        CHECK_FALSE(kd::parsePreset(json, &error));
        CHECK(error.find(why) != std::string::npos);
    };
    const auto swap = [&](std::string from, std::string to) {
        auto copy = text;
        const auto at = copy.find(from);
        REQUIRE(at != std::string::npos);
        return copy.replace(at, from.size(), to);
    };
    refuse(swap("\"label\": \"Kick\"", "\"label\": \"Snare\""), "first six pads");
    refuse(swap("\"label\": \"Kick\"", "\"label\": \"Cowbell\""), "not a role");
    refuse(swap(std::string(64, 'a'), "abc"), "SHA-256");
    refuse(swap("\"chain\": \"AAAB\"", "\"chain\": \"ABBA\""), "chain");
    refuse(swap("\"format\": \"kindred-kit\"", "\"format\": \"diptych-preset\""), "Kindred kit");
    refuse(swap("\"fill\": true", "\"fill\": true, \"sha256\": \"" + std::string(64, 'd') + "\""), "names no sound");
}

TEST_CASE("A sound's name too long for a kit is cut between characters, never the kit lost", "[preset]") {
    kd::Preset preset;
    auto& pad = preset.kit.pads[2];
    pad.sha256 = std::string(64, 'a');
    // 255 bytes, then a character of two.
    const std::string fits(255, 'n');
    pad.sound = fits + "\xc3\xa9 and more";
    std::string error;
    const auto written = kd::parsePreset(kd::serialisePreset(preset), &error);
    CAPTURE(error);
    REQUIRE(written);
    CHECK(written->kit.pads[2].sound == fits);
    CHECK(written->kit.pads[2].sha256 == pad.sha256);

    // As a session an earlier release saved it.
    pad.sound = "SHORT";
    auto text = kd::serialisePreset(preset);
    text.replace(text.find("SHORT"), 5, fits + "\xc3\xa9 and more");
    const auto old = kd::parsePreset(text, &error);
    CAPTURE(error);
    REQUIRE(old);
    CHECK(old->kit.pads[2].sound == fits);
}

TEST_CASE("A recipe's seed is its name's, the same in every build", "[preset]") {
    CHECK(kd::recipeSeed("Plain Kit") == kd::recipeSeed("Plain Kit"));
    CHECK(kd::recipeSeed("Plain Kit") != kd::recipeSeed("Plain kit"));
    CHECK(kd::recipeSeed("") == 0xcbf29ce484222325ULL);
}

TEST_CASE("Every factory kit is a recipe the codec reads, and the program list names each once", "[preset]") {
    const std::filesystem::path dir = KD_PRESETS;
    std::ifstream list(dir / "programs.txt");
    REQUIRE(list);
    std::set<std::string> listed;
    for (std::string line; std::getline(list, line);)
        if (!line.empty())
            CHECK(listed.insert(line).second);
    std::size_t kits = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".json")
            continue;
        ++kits;
        CAPTURE(entry.path().filename().string());
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto preset = kd::parsePreset(text.str(), &error);
        INFO(error);
        REQUIRE(preset);
        CHECK(listed.contains(entry.path().filename().string()));
        INFO("A factory kit names no sound: every pad is filled from the player's library or left empty");
        for (const auto& pad : preset->kit.pads) {
            CHECK(pad.sha256.empty());
            CHECK_FALSE(pad.locked);
        }
        CHECK(kd::serialisePreset(*preset) == text.str());
        int named = 0;
        for (const auto& name : preset->macroNames)
            named += name.empty() ? 0 : 1;
        CHECK(named == kd::kMacroCount);
    }
    CHECK(kits == listed.size());
    CHECK(kits >= 12);
}

TEST_CASE("The Init kit is every parameter at its default with every pad drawn from the map", "[preset]") {
    std::ifstream in(std::filesystem::path(KD_PRESETS) / "00-init.json");
    REQUIRE(in);
    std::stringstream text;
    text << in.rdbuf();
    kd::Preset init;
    init.name = "Init";
    init.category = "Drums";
    for (auto& pad : init.kit.pads)
        pad.fill = true;
    INFO("presets/00-init.json is the default kit, which every factory kit starts from: write it again from the "
         "table (every parameter at its default, the default routes, macro names and pattern, every pad filled), "
         "then run tools/build_kits.py");
    CHECK(kd::serialisePreset(init) == text.str());
}
