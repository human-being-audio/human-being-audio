// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "xd/preset.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

TEST_CASE("Every factory preset loads with eight named macros, its expression routes and free slots", "[core]") {
    std::set<std::string> names;
    std::set<int> models;
    bool hasCleanSub = false;
    bool hasDrivenSine = false;
    bool hasDrawSequence = false;
    bool hasLinkedDryBands = false;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(XD_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto preset = xd::parsePreset(text.str(), &error);
        CAPTURE(entry.path().filename().string(), error);
        REQUIRE(preset.has_value());
        ++count;
        if (preset->name == "Init") {
            CHECK(preset->routes == xd::defaultRoutes());
            CHECK(preset->params == xd::Params::defaults());
            CHECK(preset->macroNames == xd::defaultMacroNames());
        }
        CHECK(names.insert(preset->name).second);
        using P = xd::ParamId;
        const auto& p = preset->params;
        models.insert(p.choice(P::shape));
        if (p[P::lowWet] == 0.f && p[P::lowMid] == 0.f && p[P::lowHigh] == 0.f && p[P::trio] == 0.f &&
            p[P::midWet] == 1.f && p[P::highWet] == 1.f)
            hasCleanSub = true;
        if (preset->category == "Bass" && p[P::lowWet] > 0.f && p[P::lowWet] < 1.f && p[P::lowFeed] > 0.f)
            hasDrivenSine = true;
        if (p[P::lowWet] == 0.f && p[P::midWet] == 0.f && p[P::highWet] == 0.f && p[P::lowHigh] > .5f)
            hasLinkedDryBands = true;
        if (p.choice(P::shape) == static_cast<int>(xd::Shape::draw)) {
            CHECK(std::any_of(xd::kPoints.begin(), xd::kPoints.end(),
                              [&](auto id) { return p[id] != xd::spec(id).def; }));
            if (preset->category == "SEQ")
                hasDrawSequence = true;
        }
        // What the file holds is what the product would write: nothing dropped, nothing misspelt.
        CHECK(xd::serialisePreset(*preset) == text.str());
        for (int k = 0; k < xd::kMacroCount; ++k) {
            CHECK(!preset->macroNames[static_cast<std::size_t>(k)].empty());
            CHECK(preset->params[xd::macroParam(k)] == 0.0f);
            const bool routed = std::any_of(preset->routes.begin(), preset->routes.end(), [k](const xd::ModRoute& r) {
                // It moves something itself, or scales how far another source does.
                return r.active() && (r.source == xd::macroSource(k) || r.via == xd::macroSource(k));
            });
            CHECK(routed);
        }
        const auto used = std::count_if(preset->routes.begin(), preset->routes.end(),
                                        [](const xd::ModRoute& r) { return r.active(); });
        INFO("a factory preset leaves the player at least 4 free routes: move some of its routes to the macros");
        CHECK(used <= xd::kModSlotCount - 4);
    }
    INFO("Keep all 41 Drive Braid programs in the factory bank");
    CHECK(count >= 41);
    INFO("Demonstrate each transfer, a clean sub, a parallel low distortion and a sequenced drawing");
    CHECK(models.size() == xd::choices::shape.size());
    CHECK(hasCleanSub);
    CHECK(hasDrivenSine);
    CHECK(hasDrawSequence);
    INFO("Let players hear what the Low + High link adds to three clean returns");
    CHECK(hasLinkedDryBands);
}

TEST_CASE("Only a Drive Braid file identifies a Drive Braid preset", "[core]") {
    for (const auto* json : {R"({"version":1,"params":{"drive":12}})",
                             R"({"format":"diptych-preset","version":1,"params":{"mix":0.2}})"}) {
        std::string error;
        CHECK_FALSE(xd::parsePreset(json, &error));
        CHECK(error.find("Drive Braid") != std::string::npos);
    }
}

TEST_CASE("SEQ presets move a link to a repeating sixteen-step rhythm without MIDI", "[core]") {
    std::set<int> shapes;
    std::set<unsigned> accents;
    for (const auto& entry : std::filesystem::directory_iterator(XD_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream stream(entry.path());
        std::stringstream text;
        text << stream.rdbuf();
        const auto preset = xd::parsePreset(text.str());
        REQUIRE(preset);
        if (preset->category != "SEQ")
            continue;
        CAPTURE(preset->name);
        shapes.insert(preset->params.choice(xd::ParamId::shape));
        hba::core::ModPlayback<xd::Motion> modPlayback{};
        std::array<double, 16> pattern{};
        for (int i = 0; i < 32; ++i) {
            hba::dsp::LaneClock clock{};
            clock.hostPpq = (i + .5) * .25;
            xd::ModSourceValues sources{};
            double motion{};
            xd::runModulators(preset->params, preset->routes, preset->curves, clock, sources, motion, modPlayback);
            const auto v =
                xd::Matrix::moved(preset->params, xd::Matrix::sums(preset->routes, sources), xd::ParamId::lowHigh);
            const auto step = static_cast<std::size_t>(i % 16);
            if (i < 16)
                pattern[step] = v;
            else
                CHECK(std::abs(pattern[step] - v) < .0001);
        }
        const auto [lo, hi] = std::minmax_element(pattern.begin(), pattern.end());
        CHECK(*hi - *lo > .5);
        int transitions = 0;
        for (std::size_t i = 0; i < pattern.size(); ++i)
            if (std::abs(pattern[i] - pattern[(i + 1) % pattern.size()]) > .25)
                ++transitions;
        CHECK(transitions >= 6);
        unsigned mask = 0;
        for (const auto value : pattern)
            mask = (mask << 1) | static_cast<unsigned>(value > (*lo + *hi) * .5);
        accents.insert(mask);
    }
    INFO("Give every shaper a sequence and keep at least nine distinct Low + High rhythms");
    CHECK(shapes.size() == xd::choices::shape.size());
    CHECK(accents.size() >= 9);
}

TEST_CASE("A preset remembers the whole transfer, including inaudible Draw points, and every band blend", "[core]") {
    const auto old = xd::parsePreset(R"({"format":"drive-braid-preset","version":1,"name":"Original","params":{}})");
    REQUIRE(old);
    const auto shape = xd::findParam("shape");
    REQUIRE(shape);
    CHECK(old->params[*shape] == 0.0f);
    auto edited = *old;
    for (const auto key : {"lowWet", "midWet", "highWet"}) {
        const auto wet = xd::findParam(key);
        REQUIRE(wet);
        CHECK(old->params[*wet] == 1.0f);
        edited.params[*wet] = 0.37f;
    }
    for (int n = 1; n <= 16; ++n) {
        const auto point = xd::findParam("point" + std::to_string(n));
        REQUIRE(point);
        CHECK(xd::modDestFor(*point).has_value());
        edited.params[*point] = 0.12f * static_cast<float>(n - 8);
    }
    for (const auto mode : {"Classic", "Five Cell", "Uneven", "Rectify", "Draw"}) {
        const auto value = xd::parseValueText(xd::spec(*shape), mode);
        REQUIRE(value);
        edited.params[*shape] = *value;
        const auto reloaded = xd::parsePreset(xd::serialisePreset(edited));
        REQUIRE(reloaded);
        CHECK(reloaded->params == edited.params);
    }
}
