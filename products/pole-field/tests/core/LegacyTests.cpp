// SPDX-License-Identifier: AGPL-3.0-or-later
// Pole Field 1.1's presets and sessions as this version plays them. The fixtures in tests/fixtures/1.1.3 were written
// by 1.1.3's own code (a session's state and a user preset) or shipped with it (its factory bank).
#include "pf/legacy.h"
#include "pf/preset.h"
#include "pf/renamed.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {
using P = pf::ParamId;
using S = pf::ModSource;
const std::filesystem::path kOld{PF_LEGACY_FIXTURE_DIR};

std::string readText(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

// Every parameter at its default but those listed.
void checkParams(const pf::Params& got, const std::map<P, float>& expected, float margin = 1e-3f) {
    for (const auto& s : pf::kParams) {
        INFO(s.key);
        const auto found = expected.find(s.id);
        CHECK(got[s.id] == Catch::Approx(found != expected.end() ? found->second : s.def).margin(margin));
    }
}

// The routes in order: source, destination and amount.
void checkRoutes(const pf::ModRoutes& got, const std::vector<pf::ModRoute>& expected) {
    std::size_t slot = 0;
    for (const auto& route : expected) {
        INFO("slot " << slot);
        CHECK(got[slot].source == route.source);
        CHECK(got[slot].dest == route.dest);
        CHECK(got[slot].amount == Catch::Approx(route.amount).margin(1e-5));
        CHECK(got[slot].via == S::off);
        ++slot;
    }
    for (; slot < got.size(); ++slot)
        CHECK_FALSE(got[slot].active());
}

constexpr float kLn10 = 2.302585093f;

// The lanes, the Key route, the expression routes and the macros a new Pole Field starts with.
std::vector<pf::ModRoute> routesOfOldLanes() {
    return {pf::makeRoute(S::mod1, P::freq, -0.125f),   // -50% of 1.1's 24 semitones
            pf::makeRoute(S::env, P::res, 0.36f),       // Env at 60%, times Motion 60%
            pf::makeRoute(S::mod3, P::fmAmount, 0.26f), // 40% of 1.1's 65% FM
            pf::makeRoute(S::env, P::transform, 0.18f), // following Lane 2, so the envelope
            pf::makeRoute(S::key, P::freq, 1.0f),       // pitch tracking
            pf::makeRoute(S::wheel, P::morphY, 0.9f),    pf::makeRoute(S::slide, P::morphX, 0.9f),
            pf::makeRoute(S::pressure, P::morphZ, 0.8f), pf::makeRoute(S::pressure, P::drive, 0.5f),
            pf::makeRoute(S::bend, P::freq, 1.0f),       pf::makeRoute(S::macro1, P::morphX, 0.8f),
            pf::makeRoute(S::macro2, P::morphY, 0.8f),   pf::makeRoute(S::macro3, P::morphZ, 0.8f),
            pf::makeRoute(S::macro4, P::freq, 0.125f),   pf::makeRoute(S::macro5, P::res, 0.6f),
            pf::makeRoute(S::macro6, P::drive, 0.8f),    pf::makeRoute(S::macro6, P::outputGain, -0.08f),
            pf::makeRoute(S::macro7, P::motion, 0.8f),   pf::makeRoute(S::macro8, P::spread, 0.9f)};
}

// What tests/fixtures/1.1.3 "Old Lanes" plays (its Quality is the session's).
std::map<P, float> paramsOfOldLanes(float quality) {
    using F = pf::ModField;
    return {{P::morphX, 0.71f},
            {P::morphY, 0.4f},
            {P::morphZ, 0.25f},
            {P::freq, 7.0f},
            {P::res, 0.5f},
            {P::drive, 0.23f},
            {P::motion, 0.6f},
            {P::mix, 0.9f},
            {P::cube, 3.0f}, // Metal Reactor
            {P::transform, -0.2f},
            {P::topology, 1.0f}, // Hybrid
            {P::stages, 2.0f},   // 12P
            {P::spread, 0.3f},
            {P::stereoMode, 1.0f},     // Mid
            {P::glide, 40.0f * kLn10}, // a 40 ms time constant is 92 ms to 90%
            {P::fmAmount, 0.2f},
            {P::fmSource, 2.0f}, // Pitch Sine
            {P::foldType, 2.0f}, // Fold
            {P::asym, 0.2f},
            {P::drivePos, 2.0f}, // Post is After
            {P::subLock, 0.0f},
            {P::subSplit, 90.0f},
            {P::fit, 30.0f},
            {P::inputGain, 3.0f},
            {P::outputGain, -2.0f},
            {P::ceiling, -1.0f},
            {P::quality, quality},
            {P::envAttack, 12.0f * kLn10},
            {P::envRelease, 300.0f * kLn10},
            {P::envSens, 3.0f},
            // Lane 1: Ramp down at 1/8T.
            {pf::modParam(0, F::rate), 8.0f}, // 1/8
            {pf::modParam(0, F::feel), 2.0f}, // Triplet
            {pf::modParam(0, F::phase), 45.0f},
            {pf::modParam(0, F::shape), 3.0f}, // Ramp Down
            // Lane 2 was the envelope: a route now, its modulator off.
            {pf::modParam(1, F::on), 0.0f},
            // Lane 3: Custom 1-Shot at 1/4T, free at 2 Hz.
            {pf::modParam(2, F::on), 1.0f},
            {pf::modParam(2, F::rate), 7.0f}, // 1/4
            {pf::modParam(2, F::feel), 2.0f},
            {pf::modParam(2, F::phase), 0.0f},
            {pf::modParam(2, F::shape), 6.0f}, // Custom
            {pf::modParam(2, F::mode), 2.0f},  // 1-Shot is Envelope
            {pf::modParam(2, F::hz), 2.0f},
            // Lane 4 followed Lane 2, so it played the envelope too.
            {pf::modParam(3, F::on), 0.0f},
            {pf::modParam(3, F::shape), 5.0f}, // Steps
            {pf::modParam(3, F::follow), 2.0f},
            {pf::modParam(3, F::ratio), 5.0f}};
}

const hba::dsp::Curve kOldLanesCurve = hba::dsp::curves::make({{0.0f, -1.0f, 0.3f, hba::dsp::Segment::line},
                                                               {0.4f, 0.8f, 0.0f, hba::dsp::Segment::smooth},
                                                               {0.7f, 0.2f, 0.0f, hba::dsp::Segment::hold}});
} // namespace

TEST_CASE("1.1.3's factory bank converts to the bank 1.2 ships, but for the macros", "[core][preset][legacy]") {
    // 1.2's factory presets were converted from 1.1's by these rules, and their macros written after; a preset
    // renamed since is the one it became.
    std::map<std::string, pf::Preset, std::less<>> bank;
    for (const auto& entry : std::filesystem::directory_iterator(PF_PRESET_DIR))
        if (auto preset = pf::parsePreset(readText(entry.path())))
            bank.emplace(preset->name, std::move(*preset));
    int count = 0;
    std::size_t renamed = 0;
    for (const auto& entry : std::filesystem::directory_iterator(kOld / "factory")) {
        CAPTURE(entry.path().filename().string());
        std::string error;
        const auto converted = pf::parsePreset(readText(entry.path()), &error);
        CAPTURE(error);
        REQUIRE(converted.has_value());
        const auto name = hba::core::renamedTo(converted->name, pf::kRenamedPresets);
        renamed += name != converted->name ? 1 : 0;
        const auto found = bank.find(name);
        REQUIRE(found != bank.end());
        const auto* shipped = &found->second;
        CHECK(converted->category == shipped->category);
        for (const auto& s : pf::kParams) {
            INFO(s.key);
            CHECK(converted->params[s.id] == Catch::Approx(shipped->params[s.id]).margin(1e-3));
        }
        // The lanes' routes, the Key route and the expression routes, in order; the macros' routes are each preset's.
        const auto played = [](const pf::ModRoutes& routes) {
            std::vector<pf::ModRoute> out;
            for (const auto& r : routes)
                if (r.active() && (r.source < S::macro1))
                    out.push_back(r);
            return out;
        };
        const auto got = played(converted->routes);
        const auto want = played(shipped->routes);
        REQUIRE(got.size() == want.size());
        for (std::size_t i = 0; i < got.size(); ++i) {
            INFO("route " << i);
            CHECK(got[i].source == want[i].source);
            CHECK(got[i].dest == want[i].dest);
            CHECK(got[i].amount == Catch::Approx(want[i].amount).margin(1e-5));
        }
        CHECK(converted->curves == shipped->curves);
        CHECK(converted->imprint == shipped->imprint);
        ++count;
    }
    CHECK(count == 46);
    CHECK(renamed == pf::kRenamedPresets.size());
}

TEST_CASE("A user preset 1.1.3 saved converts lane by lane", "[core][preset][legacy]") {
    std::string error;
    const auto preset = pf::parsePreset(readText(kOld / "user/old-lanes.json"), &error);
    CAPTURE(error);
    REQUIRE(preset.has_value());
    CHECK(preset->name == "Old Lanes");
    CHECK(preset->category == "User");
    checkParams(preset->params, paramsOfOldLanes(pf::spec(P::quality).def)); // a preset leaves Quality to the session
    checkRoutes(preset->routes, routesOfOldLanes());
    CHECK(preset->macroNames == pf::defaultMacroNames());
    CHECK(preset->curves[2] == kOldLanesCurve);
    CHECK(preset->curves[0] == pf::defaultModCurves()[0]);
    CHECK(preset->imprint.slotEnabled(0));
    CHECK(preset->imprint.slotCorner(0).stages[0].poleHz == Catch::Approx(420.0f));
    CHECK(preset->imprint.slotCorner(0).stages[6].zeroHz == Catch::Approx(11000.0f));
}

TEST_CASE("A 1.1 session at its defaults is a new Pole Field", "[core][preset][legacy]") {
    const auto preset = pf::convertLegacySession({}, pf::defaultModCurves());
    checkParams(preset.params, {}, 0.05f); // the times rounded to 1.2's defaults
    CHECK(preset.routes == pf::defaultRoutes());
    CHECK(preset.macroNames == pf::defaultMacroNames());
}

TEST_CASE("A 1.1 session reads its values as 1.1 did", "[core][preset][legacy]") {
    // Out of range, clamped; a choice between two, rounded; a lane following itself, its own.
    const auto preset = pf::convertLegacySession({{"freq", 50.0f},
                                                  {"glide", 1000.0f},
                                                  {"cube", 2.4f},
                                                  {"morphX", std::nanf("")},
                                                  {"lane1Follow", 1.0f},
                                                  {"lane1Target", 10.0f},
                                                  {"lane1Depth", 1.0f}},
                                                 pf::defaultModCurves());
    checkParams(preset.params, {{P::freq, 36.0f}, {P::glide, 300.0f * kLn10}, {P::cube, 2.0f}, {P::mod1Follow, 1.0f}},
                0.05f); // and the times rounded to 1.2's defaults
    CHECK(preset.routes[0].source == S::mod1);
    CHECK(preset.routes[0].dest == *pf::modDestFor(P::fmAmount));
    CHECK(preset.routes[0].amount == Catch::Approx(0.65f));
}

TEST_CASE("A preset file no release wrote is refused, saying what one is", "[core][preset][legacy]") {
    for (const auto* json :
         {R"({"name": "Odd", "version": 1, "params": {}})", R"({"name": "Odd", "params": {"morphX": 0.4}})"}) {
        std::string error;
        CHECK_FALSE(pf::parsePreset(json, &error).has_value());
        CHECK(error.find("1.1") != std::string::npos);
        CHECK(error.find("version") != std::string::npos);
    }
}
