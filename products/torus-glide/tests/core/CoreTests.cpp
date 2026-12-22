// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <hba/core/test/renamed.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "tg/chord_matrix.h"
#include "tg/manifold.h"
#include "tg/modulation.h"
#include "tg/modulators.h"
#include "tg/pad.h"
#include "tg/params.h"
#include "tg/preset.h"
#include "tg/renamed.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifndef TG_PRESET_DIR
#define TG_PRESET_DIR ""
#endif

using Catch::Approx;

TEST_CASE("All parameter specs round-trip normalised values and typed text", "[core][params]") {
    const auto& specs = tg::paramSpecs();
    REQUIRE(specs.size() == tg::kParamCount);

    for (const auto& s : specs) {
        INFO(s.key);
        const float defNorm = tg::toNormalised(s, s.def);
        REQUIRE(defNorm >= 0.0f);
        REQUIRE(defNorm <= 1.0f);
        const float back = tg::fromNormalised(s, defNorm);
        REQUIRE(back == Approx(s.def).epsilon(1e-4).margin(1e-4f));
        const auto text = tg::formatValue(s, s.def);
        REQUIRE(!text.empty());
        // What a value's text says reads back as a value that says the same.
        const auto parsed = tg::parseValueText(s, text);
        REQUIRE(parsed.has_value());
        CHECK(tg::formatValue(s, *parsed) == text);
    }
    // Kit conventions: percentages are 0..1, frequencies and the envelope's times are logarithmic.
    CHECK(tg::spec(tg::ParamId::space).max == 1.0f);
    CHECK(tg::spec(tg::ParamId::space).unit == tg::Unit::percent);
    CHECK(tg::spec(tg::ParamId::filterHz).skew == 0.0f);
    CHECK(tg::spec(tg::ParamId::releaseMs).skew == 0.0f);
    CHECK(tg::parseValueText(tg::spec(tg::ParamId::filterHz), "2.4k") == Approx(2400.0f));
    CHECK(tg::parseValueText(tg::spec(tg::ParamId::space), "40") == Approx(0.4f));
}

TEST_CASE("Hosts see the macros first, seven banks of featured parameters, and the setup after them",
          "[core][params][host]") {
    int featured = 0;
    for (std::size_t i = 0; i < tg::kParamCount; ++i) {
        const auto& s = tg::kParamSpecs[i];
        featured += s.featured ? 1 : 0;
        CHECK(s.featured == (i < static_cast<std::size_t>(tg::kFeaturedCount)));
    }
    CHECK(featured == tg::kFeaturedCount);
    CHECK(featured > 0);
    CHECK(tg::kAutomatableCount == 105);
    for (int k = 0; k < tg::kMacroCount; ++k) {
        CHECK(static_cast<int>(tg::macroParam(k)) == k);
        CHECK(tg::spec(tg::macroParam(k)).featured);
    }
    for (const auto setup : {tg::ParamId::quality, tg::ParamId::mpeOut, tg::ParamId::mpeRange, tg::ParamId::keySwitch,
                             tg::ParamId::mod1Rate, tg::ParamId::mod4Swing})
        CHECK(!tg::spec(setup).featured);
    // Speed performs from a host; the rest of a modulator does not.
    CHECK(tg::spec(tg::modParam(2, tg::ModField::speed)).featured);
    CHECK(tg::spec(tg::modParam(2, tg::ModField::speed)).key == "mod3Speed");
    CHECK(tg::spec(tg::modParam(3, tg::ModField::swing)).key == "mod4Swing");
}

TEST_CASE("The matrix: sources, destinations and default routes", "[core][modulation]") {
    CHECK(tg::kModSlotCount == 32);
    // Every continuous parameter but the macros, the pad's position and the loop's phase is a destination.
    std::set<std::string_view> dests;
    for (const auto& info : tg::kModDests)
        dests.insert(tg::spec(info.param).key);
    for (const auto key :
         {"bellCenter", "bellWidth", "morph",   "gravity",  "stagger",   "filterHz",  "filterRes", "drive",
          "rissetGate", "space",     "detune",  "width",    "subAnchor", "subWarmth", "subCutoff", "pulseWidth",
          "attackMs",   "releaseMs", "glideMs", "outputDb", "mod1Speed", "mod2Phase"})
        CHECK(dests.count(key) == 1);
    for (const auto key : {"macro1", "padX", "padY", "phaseOffset", "mode", "mod1Rate"})
        CHECK(dests.count(key) == 0);
    for (const auto& info : tg::kModDests)
        CHECK(info.timing == tg::ModTiming::block);

    // Names round-trip, and an empty map is bit-identical to none for every source.
    for (int s = 0; s < tg::kModSourceCount; ++s) {
        const auto source = static_cast<tg::ModSource>(s);
        CHECK(tg::findModSource(tg::modSourceInfo(source).name) == source);
    }
    for (int s = 1; s < tg::kModSourceCount; ++s) {
        tg::ModSourceValues values{};
        for (const double v : {-1.0, -0.37, 0.0, 0.25, 0.731, 1.0}) {
            values[static_cast<std::size_t>(s)] = v;
            const auto route = tg::makeRoute(static_cast<tg::ModSource>(s), tg::ParamId::filterHz, 0.6f);
            CHECK(tg::routeSend(route, values) == v * static_cast<double>(0.6f));
        }
    }
    // The unipolar map reads a modulator's -1..1 as 0..1.
    tg::ModSourceValues values{};
    values[static_cast<std::size_t>(tg::ModSource::mod1)] = -1.0;
    const auto morph = tg::makeRoute(tg::ModSource::mod1, tg::ParamId::morph, 0.5f, tg::unipolarMap());
    CHECK(tg::routeSend(morph, values) == Approx(0.0));
    values[static_cast<std::size_t>(tg::ModSource::mod1)] = 1.0;
    CHECK(tg::routeSend(morph, values) == Approx(0.5));

    // The default patch: what the lanes and the hidden expression used to do, and eight macros.
    const auto routes = tg::defaultRoutes();
    int active = 0;
    std::set<int> macros;
    for (const auto& r : routes) {
        active += r.active() ? 1 : 0;
        if (r.source >= tg::ModSource::macro1 && r.source <= tg::ModSource::macro8)
            macros.insert(static_cast<int>(r.source));
    }
    CHECK(active >= 12);
    CHECK(active <= tg::kModSlotCount - 8);
    CHECK(macros.size() == 8);
    // Slide moves the filter an octave each way, Pressure adds a quarter of the drive, the wheel all of Morph.
    tg::ModSourceValues sources{};
    sources[static_cast<std::size_t>(tg::ModSource::slide)] = 1.0;
    sources[static_cast<std::size_t>(tg::ModSource::pressure)] = 1.0;
    sources[static_cast<std::size_t>(tg::ModSource::wheel)] = 0.25;
    tg::ModRoutes expression{};
    expression[0] = tg::makeRoute(tg::ModSource::slide, tg::ParamId::filterHz, tg::kSlideFilterAmount);
    expression[1] = tg::makeRoute(tg::ModSource::pressure, tg::ParamId::drive, tg::kPressureDriveAmount);
    expression[2] = tg::makeRoute(tg::ModSource::wheel, tg::ParamId::morph, tg::kWheelMorphAmount);
    auto p = tg::Params::defaults();
    const auto played = tg::applySums(p, tg::modSums(expression, sources));
    CHECK(played[tg::ParamId::filterHz] == Approx(2.0f * p[tg::ParamId::filterHz]).epsilon(1e-6));
    CHECK(played[tg::ParamId::drive] == Approx(p[tg::ParamId::drive] + 0.25f));
    CHECK(played[tg::ParamId::morph] == Approx(0.25f));
}

TEST_CASE("The pad's worlds do nothing until touched and move what their captions say", "[core][pad]") {
    auto p = tg::Params::defaults();
    auto untouched = p;
    const auto none = tg::pad::apply(tg::PadProgram::abyss, 0.0, 1.0, 1.0, untouched);
    CHECK(untouched.values == p.values);
    CHECK(none.velocity == 1.0);
    // Spiral's X: 25% stops the spiral, 50% is bar-locked.
    CHECK(tg::pad::velocityCurve(0.25, -2.0, 3.0) == 0.0);
    CHECK(tg::pad::velocityCurve(0.5, -2.0, 3.0) == 1.0);
    CHECK(tg::pad::velocityCurve(0.0, -2.0, 3.0) == -2.0);
    CHECK(tg::pad::velocityCurve(1.0, -2.0, 3.0) == 3.0);
    auto risset = p;
    tg::pad::apply(tg::PadProgram::risset, 1.0, 1.0, 0.5, risset);
    CHECK(risset[tg::ParamId::rissetGate] == Approx(0.96f));
    auto copedent = p;
    tg::pad::apply(tg::PadProgram::copedent, 1.0, 0.75, 0.2, copedent);
    CHECK(copedent[tg::ParamId::morph] == Approx(0.75f));
    CHECK(copedent[tg::ParamId::stagger] == Approx(0.2f));
}

TEST_CASE("Scale Gravity potential well is strictly monotonic and dwells at scale degrees", "[core][gravity]") {
    // F Phrygian (rootPc = 5, scale = 0): F (53) -> Gb (54) -> Ab (56) -> Bb (58) -> C (60)
    double prev = 52.0;
    for (int i = 0; i <= 800; ++i) {
        const double raw = 53.0 + static_cast<double>(i) * 0.01;
        const double warped = tg::applyGravity(raw, 5, 0, tg::GravityMode::scaleWells, 0.9, 41.0);
        REQUIRE(warped > prev);
        prev = warped;
    }
    // Exact scale degrees are fixed points!
    REQUIRE(tg::applyGravity(53.0, 5, 0, tg::GravityMode::scaleWells, 1.0, 41.0) == Approx(53.0).margin(1e-6));
    REQUIRE(tg::applyGravity(54.0, 5, 0, tg::GravityMode::scaleWells, 1.0, 41.0) == Approx(54.0).margin(1e-6));
    REQUIRE(tg::applyGravity(56.0, 5, 0, tg::GravityMode::scaleWells, 1.0, 41.0) == Approx(56.0).margin(1e-6));

    // Midpoint between Gb(54) and Ab(56) pulls closer to nearer scale degree when offset slightly toward Gb
    const double nearGb = tg::applyGravity(54.45, 5, 0, tg::GravityMode::scaleWells, 0.85, 41.0);
    REQUIRE(nearGb < 54.45);
    REQUIRE(nearGb > 54.0);
}

TEST_CASE("Just Intonation Gravity locks pure 3:2 fifth cleanly", "[core][gravity]") {
    const double anchor = 41.0;                              // F2
    const double pureFifth = anchor + 12.0 * std::log2(1.5); // ~48.01955
    const double locked = tg::applyGravity(48.0, 5, 0, tg::GravityMode::justIntonation, 1.0, anchor);
    REQUIRE(std::abs(locked - pureFifth) < std::abs(48.0 - pureFifth));
}

TEST_CASE("Tymoczko voice-leading solver eliminates voice crossings", "[core][voice-leading]") {
    tg::SceneMatrix m;
    m.offsets[0] = {0, 7, 12, 15, 19};
    // Intentionally scrambled Scene 1
    m.offsets[1] = {20, 14, 0, 12, 7};
    m.offsets[2] = {19, 15, 12, 7, 0};
    m.offsets[3] = {12, 0, 19, 7, 15};

    tg::optimizeVoiceLeading(m, false);
    REQUIRE(m.offsets[1][0] == Approx(0.0f));
    REQUIRE(m.offsets[1][1] == Approx(7.0f));
    REQUIRE(m.offsets[1][2] == Approx(12.0f));
    REQUIRE(m.offsets[1][3] == Approx(14.0f));
    REQUIRE(m.offsets[1][4] == Approx(20.0f));
}

TEST_CASE("Pedal-Steel Stagger differentiates arrival times and Anchor V1 locks bass", "[core][morph]") {
    const auto m = tg::matrixForPack(0);
    const auto unstaggered = tg::evaluateMorphPitches(m, 41.0, 5, 0, 0.16, 0.0, tg::GravityMode::scaleWells, 0.0,
                                                      tg::StaggerOrder::innerFirst, false, false);
    const auto staggered = tg::evaluateMorphPitches(m, 41.0, 5, 0, 0.16, 0.0, tg::GravityMode::scaleWells, 0.85,
                                                    tg::StaggerOrder::innerFirst, true, false);
    // Voice 0 anchored strictly at root offset (41.0)
    REQUIRE(staggered.pitches[0] == Approx(41.0).margin(1e-6));
    REQUIRE(unstaggered.pitches[0] < 41.0);
    // Outer voice 4 lags behind when staggered
    REQUIRE(staggered.pitches[4] != Approx(unstaggered.pitches[4]).margin(0.05));
}

TEST_CASE("Preset JSON codec preserves params, routes, curves, macro names and custom SceneMatrix", "[core][preset]") {
    tg::PresetData p;
    p.name = "Test Mobius";
    p.category = "M\xc3\xb6"
                 "bius";
    p.params.set(tg::ParamId::mode, 2.0f);
    p.params.set(tg::ParamId::gravity, 0.775f);
    p.params.set(tg::ParamId::macro3, 0.5f);
    p.params.set(tg::modParam(0, tg::ModField::shape), static_cast<float>(tg::ModShape::custom));
    p.curves[0] = hba::dsp::curves::make({{0.0f, -1.0f, -0.35f, hba::dsp::Segment::smooth},
                                          {0.33f, -0.30f, 0.0f, hba::dsp::Segment::smooth},
                                          {0.96f, 1.0f, 0.0f, hba::dsp::Segment::hold}});
    p.routes = {};
    p.routes[0] = tg::makeRoute(tg::ModSource::mod1, tg::ParamId::bellCenter, -0.4f);
    p.routes[1] = tg::makeRoute(tg::ModSource::macro3, tg::ParamId::drive, 0.7f, tg::unipolarMap());
    p.macroNames = {"Open", "Bell", "Heat", "Morph", "Pull", "Gate", "Weight", "Air"};
    p.matrix = tg::matrixForPack(6);
    p.matrix.offsets[2][3] = 17.5f;
    p.matrix.isCustom = true;

    const auto dumped = tg::serialisePresetJson(p);
    std::string error;
    const auto loaded = tg::parsePresetJson(dumped, &error);
    REQUIRE(loaded.has_value());
    CHECK(loaded->name == "Test Mobius");
    CHECK(loaded->params.choice(tg::ParamId::mode) == 2);
    CHECK(loaded->params.real(tg::ParamId::gravity) == 0.775f);
    CHECK(loaded->params.real(tg::ParamId::macro3) == 0.5f);
    CHECK(loaded->curves[0] == p.curves[0]);
    CHECK(loaded->routes == p.routes);
    CHECK(loaded->macroNames == p.macroNames);
    CHECK(loaded->matrix.isCustom);
    CHECK(loaded->matrix.offsets[2][3] == Approx(17.5f));
    // Session state round-trips every slot.
    CHECK(tg::parseRoutes(tg::serialiseRoutes(p.routes)) == p.routes);
    CHECK(tg::parseMacroNames(tg::serialiseMacroNames(p.macroNames)) == p.macroNames);
}

TEST_CASE("Every factory preset loads, names eight macros, rests them at 0 and leaves four slots free",
          "[core][preset][factory]") {
    int count = 0;
    std::set<std::string> firstNames;
    std::set<std::set<tg::ModDest>> gestures;
    for (const auto& entry : std::filesystem::directory_iterator(TG_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        INFO(entry.path().filename().string());
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto preset = tg::parsePresetJson(text.str(), &error);
        INFO(error);
        REQUIRE(preset.has_value());
        ++count;
        int active = 0;
        std::set<int> macros;
        std::set<tg::ModDest> targets;
        bool shaped = false;
        for (const auto& r : preset->routes) {
            if (r.active() && r.source == tg::ModSource::macro1 && r.dest != tg::modDestFor(tg::ParamId::outputDb)) {
                targets.insert(r.dest);
                shaped |= !r.map.empty();
            }
            active += r.active() ? 1 : 0;
            if (r.active() && r.source >= tg::ModSource::macro1 && r.source <= tg::ModSource::macro8)
                macros.insert(static_cast<int>(r.source));
        }
        CHECK(active <= tg::kModSlotCount - 4);
        CHECK(macros.size() == 8);
        CHECK(shaped);
        CHECK_FALSE(targets.empty());
        CHECK(gestures.insert(targets).second);
        CHECK(firstNames.insert(preset->macroNames.front()).second);
        const std::set<std::string> names(preset->macroNames.begin(), preset->macroNames.end());
        CHECK(names.size() == tg::kMacroCount);
        for (int k = 0; k < tg::kMacroCount; ++k) {
            CHECK(preset->params[tg::macroParam(k)] == 0.0f);
            CHECK(!preset->macroNames[static_cast<std::size_t>(k)].empty());
        }
        // A preset written back reads the same.
        const auto again = tg::parsePresetJson(tg::serialisePresetJson(*preset));
        REQUIRE(again.has_value());
        CHECK(again->params.values == preset->params.values);
        CHECK(again->routes == preset->routes);
    }
    CHECK(count == 100);
}

TEST_CASE("captureChordIntoScene captures 1..5 held MIDI notes cleanly and marks custom", "[core][capture]") {
    auto m = tg::matrixForPack(0);
    const std::array<int, 3> triad{41, 48, 54}; // F2, C3, Gb3 (Phrygian b9) relative to F2 (41)
    REQUIRE(tg::captureChordIntoScene(m, 1, triad.data(), 3, 41, false, false));
    REQUIRE(m.isCustom);
    REQUIRE(m.offsets[1][0] == Approx(0.0f));
    REQUIRE(m.offsets[1][1] == Approx(7.0f));
    REQUIRE(m.offsets[1][2] == Approx(13.0f));
    // Padded voices double lower tones an octave up
    REQUIRE(m.offsets[1][3] == Approx(12.0f));
    REQUIRE(m.offsets[1][4] == Approx(19.0f));
}

TEST_CASE("A Motion modulator's Speed reads and types as the step it plays", "[core][params][motion]") {
    const auto& speed = tg::spec(tg::ParamId::mod2Speed);
    CHECK(tg::formatValue(speed, 1.22f) == "\xc3\x97"
                                           "1");
    CHECK(tg::formatValue(speed, 1.23f) == "\xc3\x97"
                                           "1.5");
    CHECK(tg::formatValue(speed, 0.5f) == "\xc3\xb7"
                                          "2");
    CHECK(tg::parseValueText(speed, "x2") == 2.0f);
    CHECK(tg::parseValueText(speed, "1/2") == 0.5f);
    CHECK(tg::parseValueText(speed, "half") == 0.5f);
    CHECK(!tg::parseValueText(speed, "fast").has_value());
    for (const double step : hba::dsp::kLaneSpeeds) {
        const auto text = tg::formatValue(speed, static_cast<float>(step));
        const auto back = tg::parseValueText(speed, text);
        REQUIRE(back.has_value());
        CHECK(*back == Approx(step).epsilon(1e-6));
    }
}

TEST_CASE("Key Glide, Attack and Release are times: 90% of the way, and -60 dB", "[core][params][envelope]") {
    using tg::manifold::attackTau, tg::manifold::glideTau, tg::manifold::releaseTau;
    CHECK(1.0 - std::exp(-0.055262 / glideTau(55.262)) == Approx(0.9).epsilon(1e-9));
    CHECK(1.0 - std::exp(-0.120 / attackTau(120.0)) == Approx(0.9).epsilon(1e-9));
    CHECK(20.0 * std::log10(std::exp(-2.0 / releaseTau(2000.0))) == Approx(-60.0).epsilon(1e-9));
    // A preset's old one-pole time constants came across unchanged.
    CHECK(glideTau(tg::spec(tg::ParamId::glideMs).def) == Approx(0.024).epsilon(1e-5));
    CHECK(tg::manifold::envelopeAt(0.120, 120.0, 1000.0, 10.0) == Approx(0.9).epsilon(1e-9));
}

namespace {
std::string readText(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

std::vector<tg::ModRoute> routesFrom(const tg::ModRoutes& routes, tg::ModSource source) {
    std::vector<tg::ModRoute> found;
    for (const auto& route : routes)
        if (route.source == source)
            found.push_back(route);
    return found;
}
} // namespace

TEST_CASE("A preset from Torus Glide 2.0 opens in today's units, as the factory's own moved", "[core][preset]") {
    // Two of the 2.0 factory presets (version 1) as 2.0 wrote them, beside the files the move to 2.1 made of them:
    // every parameter, the lanes' curves and their routes come out as the move made them by hand.
    const std::array<std::pair<const char*, std::string_view>, 2>
        presets{
            {
                {"01 Sidewinder F Bass 4Bar.json",
                 R"json({"format":"torus-glide-preset","version":1,"name":"Sidewinder F Bass 4Bar","category":"Spiral","params":{"mode":"Spiral","rootKey":"F","scale":"Phrygian","spiralDir":"Rise","loopBars":"4 Bars","spiralRatio":"Octave (2:1)","spiralStack":"Single Bass","bellCenter":240.0,"bellWidth":82.0,"timbre":"Reese Saw","detune":16.0,"width":76.0,"subAnchor":92.0,"subCutoff":86.0,"drive":56.0,"driveModel":"Tube","filterHz":1650.0,"filterRes":28.0,"rissetGate":0.0,"attackMs":8.0,"releaseMs":140.0,"lane1Rate":"4 Bars","lane1Depth":28.0,"lane1Target":"Bell Center","lane2Rate":"2 Bars","lane2Depth":36.0,"lane2Target":"Filter","outputDb":-3.0},"lane1Curve":[[0.0,-1.0,0.0,"line"],[0.995,1.0,0.0,"hold"]],"lane2Curve":[[0.0,-0.6,0.0,"smooth"],[0.5,0.9,0.0,"smooth"]]})json"},
                {"08 Phrygian Slide Table.json", R"json({"format":"torus-glide-preset","version":1,"name":"Phrygian Slide Table","category":"Copedent","params":{"mode":"Copedent","rootKey":"F","scale":"Phrygian","voicingPack":"Phrygian Tension","morph":0.0,"morphAuto":true,"gravity":65.0,"gravityMode":"Scale Wells","stagger":52.0,"staggerOrder":"Inner First","anchorSub":false,"timbre":"Reese Saw","detune":11.0,"width":84.0,"subAnchor":80.0,"subCutoff":84.0,"drive":38.0,"driveModel":"Tube","filterHz":2600.0,"filterRes":20.0,"attackMs":24.0,"releaseMs":360.0,"lane1Rate":"4 Bars","lane1Depth":100.0,"lane1Target":"Morph","lane2Rate":"2 Bars","lane2Depth":28.0,"lane2Target":"Filter","outputDb":-3.0},"lane1Curve":[[0.0,-1.0,-0.35,"smooth"],[0.33,-0.3,0.0,"smooth"],[0.67,0.35,0.0,"smooth"],[0.96,1.0,0.0,"smooth"]],"lane2Curve":[[0.0,-0.6,0.0,"smooth"],[0.5,0.9,0.0,"smooth"]]})json"},
            }};
    for (const auto& [file, json] : presets) {
        INFO(file);
        const auto then = tg::parsePresetJson(json);
        const auto now = tg::parsePresetJson(readText(std::filesystem::path(TG_PRESET_DIR) / file));
        REQUIRE(then.has_value());
        REQUIRE(now.has_value());
        for (const auto& s : tg::kParamSpecs) {
            INFO(s.key);
            CHECK(then->params.real(s.id) == Approx(now->params.real(s.id)).epsilon(1e-5).margin(1e-6));
        }
        CHECK(then->curves[0] == now->curves[0]);
        CHECK(then->curves[1] == now->curves[1]);
        for (const auto source : {tg::ModSource::mod1, tg::ModSource::mod2, tg::ModSource::wheel, tg::ModSource::slide,
                                  tg::ModSource::pressure}) {
            const auto a = routesFrom(then->routes, source);
            const auto b = routesFrom(now->routes, source);
            REQUIRE(a.size() == b.size());
            for (std::size_t i = 0; i < a.size(); ++i) {
                CHECK(a[i].dest == b[i].dest);
                CHECK(a[i].amount == Approx(b[i].amount).margin(1e-6)); // the files keep six figures
                CHECK(a[i].map == b[i].map);
                CHECK(a[i].via == b[i].via);
            }
        }
        CHECK(then->macroNames == tg::defaultMacroNames());
        CHECK(then->matrix == tg::matrixForPack(then->params.choice(tg::ParamId::voicingPack)));
    }
}

TEST_CASE("A 2.0 preset's lane without Auto-Morph, on the gate or at zero moves as 2.0 moved it", "[core][preset]") {
    const auto parsed = tg::parsePresetJson(
        R"({"version":1,"params":{"morphAuto":false,"lane1Target":"Morph","lane1Depth":-60.0,"lane1Rate":"1/2 Bar",
            "lane2Target":"Risset Gate","lane2Depth":40.0,"lane2Rate":"1/4 Bar","mode":"Mobius"}})");
    REQUIRE(parsed.has_value());
    const auto morph = routesFrom(parsed->routes, tg::ModSource::mod1);
    REQUIRE(morph.size() == 1);
    CHECK(morph[0].dest == *tg::modDestFor(tg::ParamId::morph));
    CHECK(morph[0].amount == Approx(-0.3f)); // half its depth either side
    CHECK(morph[0].map == hba::dsp::MapCurve{});
    const auto gate = routesFrom(parsed->routes, tg::ModSource::mod2);
    REQUIRE(gate.size() == 1);
    CHECK(gate[0].dest == *tg::modDestFor(tg::ParamId::rissetGate));
    CHECK(gate[0].amount == Approx(0.4f));
    CHECK(gate[0].map == tg::unipolarMap());
    CHECK(parsed->params.choice(tg::modParam(0, tg::ModField::rate)) == 6); // 1/2
    CHECK(parsed->params.choice(tg::modParam(1, tg::ModField::rate)) == 7); // 1/4
    CHECK(parsed->params.choice(tg::ParamId::padProgram) == static_cast<int>(tg::PadProgram::mobius));

    const auto silent = tg::parsePresetJson(R"({"version":1,"params":{"lane1Depth":0.0,"lane2Depth":0}})");
    REQUIRE(silent.has_value());
    CHECK(routesFrom(silent->routes, tg::ModSource::mod1).empty());
    CHECK(routesFrom(silent->routes, tg::ModSource::mod2).empty());
    CHECK(silent->params.real(tg::modParam(0, tg::ModField::on)) == 0.0f);
    CHECK(silent->params.real(tg::modParam(1, tg::ModField::on)) == 0.0f);
}

TEST_CASE("A preset that names a renamed choice by its old label loads as by its new one", "[core][preset]") {
    for (const auto& renamed : tg::kRenamedLabels) {
        INFO(renamed.was);
        int choices = 0;
        for (std::size_t i = 0; i < tg::kParamSpecs.size(); ++i) {
            const auto& s = tg::kParamSpecs[i];
            const auto at = std::find(s.choices.begin(), s.choices.end(), renamed.is);
            if (at == s.choices.end())
                continue;
            INFO(s.key);
            tg::PresetData preset;
            preset.name = "Renamed";
            preset.params.values[i] = static_cast<float>(at - s.choices.begin());
            const auto json = tg::serialisePresetJson(preset);
            auto old = hba::core::Json::parse(json);
            REQUIRE(hba::core::test::restoreOldLabel(old, s.key, renamed) == 1);
            const auto now = tg::parsePresetJson(json);
            const auto then = tg::parsePresetJson(old.dump());
            REQUIRE(now.has_value());
            REQUIRE(then.has_value());
            CHECK(now->params.values[i] == preset.params.values[i]);
            CHECK(then->params.values == now->params.values);
            ++choices;
        }
        CHECK(choices > 0);
    }
}
