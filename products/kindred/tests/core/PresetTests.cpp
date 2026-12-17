// SPDX-License-Identifier: AGPL-3.0-or-later
#include "kd/preset.h"

#include <catch2/catch_test_macros.hpp>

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

TEST_CASE("A recipe's seed is its name's, the same in every build", "[preset]") {
    CHECK(kd::recipeSeed("Plain Kit") == kd::recipeSeed("Plain Kit"));
    CHECK(kd::recipeSeed("Plain Kit") != kd::recipeSeed("Plain kit"));
    CHECK(kd::recipeSeed("") == 0xcbf29ce484222325ULL);
}
