// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cd/dsp_law.h"
#include "cd/modulation.h"
#include "cd/params.h"
#include "cd/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <set>
#include <string>

TEST_CASE("Phase Weld parameter contract: 64 automatable parameters, unique keys, Push banks", "[core]") {
    std::set<std::string> keys;
    int automatable = 0;
    for (std::size_t i = 0; i < cd::kParamCount; ++i) {
        const auto& s = cd::kParams[i];
        REQUIRE(!s.key.empty());
        REQUIRE(!s.name.empty());
        REQUIRE(keys.insert(std::string(s.key)).second);
        REQUIRE(s.def >= s.min);
        REQUIRE(s.def <= s.max);
        if (s.automatable)
            ++automatable;
        const auto found = cd::findParam(s.key);
        REQUIRE(found.has_value());
        REQUIRE(static_cast<std::size_t>(*found) == i);
    }
    REQUIRE(automatable == 64);
    for (int m = 0; m < cd::kMacroCount; ++m) {
        REQUIRE(cd::spec(cd::macroParam(m)).automatable);
        REQUIRE(static_cast<int>(cd::macroParam(m)) == m);
    }
}

TEST_CASE("Phase Weld normalisation and text formatting round-trip", "[core]") {
    for (std::size_t i = 0; i < cd::kParamCount; ++i) {
        const auto& s = cd::kParams[i];
        if (s.kind == cd::ParamKind::continuous) {
            for (float norm : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
                const float real = cd::fromNormalised(s, norm);
                REQUIRE(std::isfinite(real));
                REQUIRE(real >= s.min - 1e-4f);
                REQUIRE(real <= s.max + 1e-4f);
                const float back = cd::toNormalised(s, real);
                REQUIRE(back == Catch::Approx(norm).margin(1e-3f));
            }
        } else {
            const int maxStep = static_cast<int>(std::lround(s.max));
            for (int step = 0; step <= maxStep; ++step) {
                const float norm = maxStep > 0 ? static_cast<float>(step) / static_cast<float>(maxStep) : 0.0f;
                const float real = cd::fromNormalised(s, norm);
                REQUIRE(real == Catch::Approx(static_cast<float>(step)).margin(1e-4f));
                REQUIRE(cd::toNormalised(s, real) == Catch::Approx(norm).margin(1e-4f));
            }
        }
        const std::string text = cd::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = cd::parseValueText(s, text);
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == Catch::Approx(s.def).margin(std::max(0.05f, (s.max - s.min) * 0.02f)));
    }
}

TEST_CASE("Phase Weld preset JSON round-trip preserves params, routes, curves, and metadata", "[core]") {
    cd::Preset p;
    p.name = "Magnetic Halo";
    p.category = "Stereo Parting";
    p.params[cd::ParamId::force] = -0.72f;
    p.params[cd::ParamId::parting] = 0.88f;
    p.params[cd::ParamId::subLock] = 0.95f;
    p.params[cd::ParamId::subFreq] = 92.0f;
    p.params[cd::ParamId::partMode] = static_cast<float>(cd::PartMode::keyPan);
    p.params[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::peer2);
    p.params[cd::ParamId::peerRole] = static_cast<float>(cd::PeerRole::pad);
    p.params[cd::ParamId::peerSendBus] = static_cast<float>(cd::PeerSendBus::peer3);
    p.macroNames[0] = "Force";
    p.macroNames[1] = "Parting";
    p.routes[0] = {cd::ModSource::macro1, *cd::modDestFor(cd::ParamId::force), -0.8f, cd::MapCurve{}};
    p.routes[1] = {cd::ModSource::collision, *cd::modDestFor(cd::ParamId::partWidth), 0.6f, cd::MapCurve{}};
    p.params[cd::ParamId::mod1Shape] = static_cast<float>(cd::ModShape::custom);
    p.curves[0] = cd::curves::rampUp();

    const std::string json = cd::serialisePreset(p);
    std::string err;
    const auto parsed = cd::parsePreset(json, &err);
    REQUIRE(err.empty());
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->name == p.name);
    REQUIRE(parsed->category == p.category);
    REQUIRE(parsed->params[cd::ParamId::force] == Catch::Approx(-0.72f).margin(1e-4f));
    REQUIRE(parsed->params[cd::ParamId::parting] == Catch::Approx(0.88f).margin(1e-4f));
    REQUIRE(parsed->params[cd::ParamId::subLock] == Catch::Approx(0.95f).margin(1e-4f));
    REQUIRE(parsed->params[cd::ParamId::partMode] == Catch::Approx(static_cast<float>(cd::PartMode::keyPan)));
    REQUIRE(parsed->params[cd::ParamId::triggerSource] == Catch::Approx(static_cast<float>(cd::TriggerSource::peer2)));
    REQUIRE(parsed->routes[0].source == cd::ModSource::macro1);
    REQUIRE(parsed->routes[0].amount == Catch::Approx(-0.8f).margin(1e-4f));
    REQUIRE(parsed->routes[1].source == cd::ModSource::collision);
    REQUIRE(parsed->macroNames[0] == "Force");
    REQUIRE(parsed->curves[0] == p.curves[0]);
}

TEST_CASE("Phase Weld analytical DSP laws: STN sum-to-unity, Bark monotonic, Allpass phase exact", "[core]") {
    for (int i = 0; i < cd::kBarkCount; ++i) {
        REQUIRE(cd::law::kBarkEdgesHz[static_cast<std::size_t>(i)] <
                cd::law::kBarkEdgesHz[static_cast<std::size_t>(i + 1)]);
        REQUIRE(cd::law::kBarkCentersHz[static_cast<std::size_t>(i)] >
                cd::law::kBarkEdgesHz[static_cast<std::size_t>(i)]);
        REQUIRE(cd::law::kBarkCentersHz[static_cast<std::size_t>(i)] <
                cd::law::kBarkEdgesHz[static_cast<std::size_t>(i + 1)]);
    }

    for (float f : {0.0f, 0.5f, 1.0f}) {
        for (float h : {0.0f, 0.25f, 0.5f, 1.0f, 3.0f}) {
            for (float v : {0.0f, 0.25f, 0.5f, 1.0f, 3.0f}) {
                const auto m = cd::law::stnFuzzyMasks(h, v, f);
                REQUIRE(m[0] >= 0.0f);
                REQUIRE(m[1] >= 0.0f);
                REQUIRE(m[2] >= 0.0f);
                REQUIRE(m[0] + m[1] + m[2] == Catch::Approx(1.0f).margin(1e-6f));
            }
        }
    }

    // 4+4 Elliptic Bilinear Hilbert Allpass: exact unity magnitude and < 0.11 deg quadrature across 20..400 Hz.
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        for (double hz : {20.0, 35.0, 55.0, 80.0, 120.0, 200.0, 350.0, 400.0}) {
            const auto hI = cd::law::hilbertBranchResponse(hz, cd::law::kHilbertPolesI, sr);
            const auto hQ = cd::law::hilbertBranchResponse(hz, cd::law::kHilbertPolesQ, sr);
            REQUIRE(std::abs(hI) == Catch::Approx(1.0).margin(1.0e-12));
            REQUIRE(std::abs(hQ) == Catch::Approx(1.0).margin(1.0e-12));
            REQUIRE(std::abs(cd::law::hilbertQuadratureErrorDeg(hz, sr)) < 0.11);
        }
    }

    // Shared parting slope weighting matches bounds and neutral pivot.
    for (double bn : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        REQUIRE(cd::law::partingSlopeWeight(bn, 0.5) == Catch::Approx(1.0).margin(1.0e-12));
        for (double sl : {0.0, 0.25, 0.75, 1.0}) {
            const double w = cd::law::partingSlopeWeight(bn, sl);
            REQUIRE(w >= 0.35);
            REQUIRE(w <= 1.5);
        }
    }
}

TEST_CASE("Phase Weld factory programs keep their order, with a distinct first move and room to edit", "[core][bank]") {
    const std::filesystem::path directory{CD_PRESETS_DIR};
    std::ifstream programs(directory / "programs.txt");
    REQUIRE(programs);
    std::map<std::string, int> categories;
    std::set<std::string> names;
    std::set<std::string> firstNames;
    std::set<std::set<cd::ModDest>> firstGestures;
    std::set<cd::MacroNames> layouts;
    std::string last;
    for (std::string file; std::getline(programs, file);) {
        INFO(file);
        CHECK(file > last);
        last = file;
        std::ifstream in(directory / file);
        REQUIRE(in);
        std::ostringstream text;
        text << in.rdbuf();
        const auto preset = cd::parsePreset(text.str());
        REQUIRE(preset.has_value());
        CHECK(names.insert(preset->name).second);
        ++categories[preset->category];
        std::array<std::set<cd::ModDest>, cd::kMacroCount> moves;
        int used = 0;
        for (const auto& route : preset->routes) {
            if (!route.active())
                continue;
            ++used;
            for (int i = 0; i < cd::kMacroCount; ++i)
                if (route.source == cd::macroSource(i))
                    moves[static_cast<std::size_t>(i)].insert(route.dest);
        }
        CHECK(used <= cd::kModSlotCount - 4);
        CHECK(firstNames.insert(preset->macroNames.front()).second);
        CHECK(firstGestures.insert(moves.front()).second);
        CHECK(layouts.insert(preset->macroNames).second);
        for (int i = 0; i < cd::kMacroCount; ++i) {
            INFO("Macro " << i + 1);
            CHECK(preset->params[cd::macroParam(i)] == 0.0f);
            CHECK(moves[static_cast<std::size_t>(i)].size() >= 2);
        }
    }
    CHECK(names.size() == 100);
    CHECK(categories.size() == 10);
    for (const auto* pair : {"Kick & Bass", "Voice & Keys", "Snare & Synth", "Break & Reese"})
        CHECK(categories[pair] == 16);
}
