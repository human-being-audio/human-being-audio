// SPDX-License-Identifier: GPL-3.0-or-later
#include "lc/legacy.h"
#include "lc/params.h"
#include "lc/preset.h"
#include "lc/renamed.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <utility>

// The files in tests/fixtures/2.0.4 were written by Livecut Redux 2.0.4 itself (its factory bank as it shipped; the
// user presets by its own Save).
namespace {
using P = lc::ParamId;
const std::filesystem::path kOld{LC_LEGACY_FIXTURE_DIR};

std::string readText(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

// Every parameter at its default but those listed, each within a float's rounding of the value given.
void checkParams(const lc::Params& got, std::initializer_list<std::pair<P, float>> changed) {
    for (const auto& s : lc::kParamSpecs) {
        const auto it = std::find_if(changed.begin(), changed.end(), [&](const auto& c) { return c.first == s.id; });
        INFO(s.key);
        CHECK(got[s.id] == Catch::Approx(it == changed.end() ? s.def : it->second).margin(1e-4));
    }
}
} // namespace

TEST_CASE("2.0.4 imports keep their timing when the factory version goes straight", "[core][preset][legacy]") {
    // An effect 2.1 added to a preset at Mix 0, for a macro to bring in, plays nothing at rest.
    const auto atRest = [](lc::Params p) {
        for (const std::string_view effect : {"shift", "transient", "drive"}) {
            const auto mix = lc::findParam(std::string(effect) + "Mix");
            REQUIRE(mix.has_value());
            if (p[*mix] != 0.0f)
                continue;
            for (const auto& s : lc::kParamSpecs)
                if (s.key.starts_with(effect))
                    p[s.id] = s.def;
        }
        return p;
    };
    std::map<std::string, lc::PresetData, std::less<>> shipped;
    for (const auto& entry : std::filesystem::directory_iterator(LC_FACTORY_PRESET_DIR))
        if (auto preset = lc::parsePresetJson(readText(entry.path())))
            shipped.emplace(preset->name, std::move(*preset));
    int count = 0;
    std::size_t renamed = 0;
    for (const auto& entry : std::filesystem::directory_iterator(kOld / "factory")) {
        INFO(entry.path().filename().string());
        std::string error;
        const auto converted = lc::parsePresetJson(readText(entry.path()), &error);
        INFO(error);
        REQUIRE(converted.has_value());
        const auto name = hba::core::renamedTo(converted->name, lc::kRenamedPresets);
        renamed += name != converted->name ? 1 : 0;
        const auto now = shipped.find(name);
        REQUIRE(now != shipped.end());
        CHECK(converted->category == now->second.category);
        auto expected = converted->params;
        if (converted->category == "Perform" || converted->category == "Jungle" || converted->category == "Neuro")
            expected.set(P::straight, 1.f);
        if (name == "Ghost Roll 16s" || name == "Break 172 Chopper")
            expected.set(P::swing, .5f);
        CHECK(expected == atRest(now->second.params));
        CHECK(converted->routes == lc::defaultRoutes());
        ++count;
    }
    CHECK(count == 28);
    CHECK(renamed == 4);
}

TEST_CASE("A Classic preset 2.0.4 saved converts key by key", "[core][preset][legacy]") {
    const auto preset = lc::parsePresetJson(readText(kOld / "user/old-groove.json"));
    REQUIRE(preset.has_value());
    CHECK(preset->name == "Old Groove");
    checkParams(preset->params, {{P::procedure, static_cast<float>(lc::Procedure::flip)}, // GrainCut maps to Flip
                                 {P::grid, 3.0f},                                         // 16
                                 {P::seed, 5.0f},
                                 {P::declick, 2.5f},
                                 {P::ampMin, 0.74f},
                                 {P::ampMax, 0.89f},
                                 {P::warpSlices, 0.42f},
                                 {P::warpAccel, 0.8f},
                                 {P::swing, 0.58f}, // 58%
                                 {P::driveOn, 1.0f},
                                 {P::driveMode, 1.0f}, // Wavefold
                                 {P::driveDb, 12.5f},
                                 {P::grainSize, 80.0f},
                                 {P::interval2, 5.0f},
                                 {P::effectOrder, 2.0f}, // Impact, Shift, Resonator
                                 {P::subAnchor, 95.0f},
                                 {P::limiter, 1.0f}}); // and the pad's X, which Classic didn't play, is gone
    CHECK(preset->routes == lc::defaultRoutes());
    CHECK(preset->macroNames == lc::defaultMacroNames());
}

TEST_CASE("A Pad preset 2.0.4 saved plays its program at its X and Y", "[core][preset][legacy]") {
    // Glitch at X 0.7, Y 0.3, Seed 3: SQPusher on a 32nd grid, crushed to 11.4 bits, pitched down to -480 cents.
    const auto preset = lc::parsePresetJson(readText(kOld / "user/pad-glitch-latch.json"));
    REQUIRE(preset.has_value());
    CHECK(preset->category == "Perform");
    checkParams(preset->params, {{P::procedure, 2.0f}, // SQPusher
                                 {P::seed, 305.0f},    // the program's 303, rolled on twice
                                 {P::grid, 6.0f},      // 32
                                 {P::phraseMax, 2.0f},
                                 {P::activity, 0.755f},
                                 {P::crusher, 1.0f},
                                 {P::bitsMin, 11.4f},
                                 {P::bitsMax, 11.4f},
                                 {P::pitchMin, -480.0f},
                                 {P::mix, 0.8f},
                                 {P::subAnchor, 110.0f},
                                 {P::limiter, 1.0f},
                                 {P::quantize, 1.0f},   // Bar
                                 {P::straight, 1.0f}}); // Gain Low, which the pad didn't play, stays at 100%
}

TEST_CASE("A 2.0 session converts by 2.0's own reading", "[core][state][legacy]") {
    // 2.0's defaults are 2.1's, so a session that left everything alone plays 2.1's defaults. Without a surface it
    // was saved before the Pad, and 2.0 opened it on Classic.
    CHECK(lc::convertLegacySession({}) == lc::Params::defaults());
    // Out of range, non-finite and fractional values are taken as 2.0 took them.
    checkParams(lc::convertLegacySession({{"surface", 1.0f},
                                          {"seed", 40.0f},
                                          {"swing", 66.0f},
                                          {"maxRepeats", 2.4f},
                                          {"minAmp", std::numeric_limits<float>::quiet_NaN()},
                                          {"impactFilterEnabled", 0.5f},
                                          {"impactDriveMode", 7.0f},
                                          {"resonanceFreeze", 0.51f}}),
                {{P::seed, 16.0f}, {P::swing, 0.66f}, {P::repeatsMax, 2.0f}, {P::driveMode, 1.0f}, {P::freeze, 1.0f}});
    // The Pad cut while touched or held; Held does, from Cut and Latch. Rush at X 0.75, Y 0.6: a three-beat roll
    // that rushes and rises.
    checkParams(lc::convertLegacySession({{"surface", 0.0f},
                                          {"padProgram", 7.0f},
                                          {"padX", 0.75f},
                                          {"padY", 0.6f},
                                          {"padTouch", 1.0f},
                                          {"hold", 1.0f},
                                          {"stutterChance", 0.1f}}),
                {{P::procedure, 4.0f},
                 {P::seed, 808.0f},
                 {P::grid, 3.0f},
                 {P::phraseMax, 2.0f},
                 {P::rollBeats, 3.0f},
                 {P::rollCurve, 0.5f},
                 {P::rollPitch, 250.0f},
                 {P::play, 1.0f},
                 {P::held, 1.0f}});
}

TEST_CASE("A preset file no release wrote is refused, saying what one is", "[core][preset][legacy]") {
    for (const char* other : {R"({"format": "livecut-redux-preset", "version": 2, "params": {"seed": 3}})",
                              R"({"format": "livecut-redux-preset", "version": 3.0, "params": {"seed": 3}})",
                              R"({"version": 3, "params": {"seed": 3}})", R"({"format": "other", "version": 3})"}) {
        INFO(other);
        std::string error;
        CHECK(!lc::parsePresetJson(other, &error).has_value());
        CHECK(error.find("2.1") != std::string::npos);
        CHECK(error.find("Livecut Redux 3") == std::string::npos);
    }
    std::string error;
    CHECK(!lc::parsePresetJson(R"({"category": "User", "seed": 3})", &error).has_value());
    CHECK(error.find("name") != std::string::npos);
}
