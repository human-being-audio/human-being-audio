// SPDX-License-Identifier: AGPL-3.0-or-later
#include "sb/archetypes.h"
#include "sb/formulas.h"
#include "sb/modal_models.h"
#include "sb/modulation.h"
#include "sb/params.h"
#include "sb/performance.h"
#include "sb/preset.h"
#include "sb/renamed.h"

#include <hba/core/test/renamed.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#ifndef SB_PRESET_DIR
#define SB_PRESET_DIR ""
#endif

TEST_CASE("Strike Body's parameter table normalises, formats and parses every parameter", "[core]") {
    const auto& specs = sb::paramSpecs();
    REQUIRE(specs.size() == sb::kParamCount);
    CHECK(sb::kAutomatableCount <= 64);
    for (int k = 0; k < sb::kMacroCount; ++k)
        CHECK(static_cast<int>(sb::macroParam(k)) == k);

    for (const auto& s : specs) {
        CAPTURE(s.key);
        REQUIRE(sb::findParam(s.key) == &s);
        const float norm = sb::toNormalised(s, s.def);
        REQUIRE(norm >= 0.0f);
        REQUIRE(norm <= 1.0f);
        REQUIRE(sb::fromNormalised(s, norm) == Catch::Approx(s.def).epsilon(1e-4).margin(1e-5));
        const std::string text = sb::formatValue(s, s.def);
        REQUIRE(!text.empty());
        // Every value reads back to one that prints the same, across the range.
        for (float n : {0.0f, 0.1f, 0.37f, 0.5f, 0.83f, 1.0f}) {
            const float v = sb::fromNormalised(s, n);
            const auto shown = sb::formatValue(s, v);
            const auto back = sb::parseValueText(s, shown);
            CAPTURE(shown);
            REQUIRE(back.has_value());
            CHECK(sb::formatValue(s, *back) == shown);
        }
    }
    // Percentages are stored 0..1 (or -1..1), and the logarithmic parameters use the kit's skew (0).
    CHECK(sb::spec(sb::ParamId::drive).max == 1.0f);
    CHECK(sb::spec(sb::ParamId::scoopAmt).min == -1.0f);
    for (const auto id : {sb::ParamId::bodyHz, sb::ParamId::clickTone, sb::ParamId::wireTone, sb::ParamId::disperserHz,
                          sb::ParamId::pitchTime, sb::ParamId::bodyDecay, sb::ParamId::shellDecay,
                          sb::ParamId::wireDecay, sb::ParamId::wireDuckMs})
        CHECK(sb::spec(id).skew == 0.0f);
}

TEST_CASE("Typed values read in the shared spellings", "[core]") {
    const auto read = [](sb::ParamId id, const char* text) { return sb::parseValueText(sb::spec(id), text); };
    CHECK(read(sb::ParamId::clickTone, "2.4k") == 2400.0f);
    CHECK(read(sb::ParamId::bodyHz, "185 Hz") == 185.0f);
    CHECK(read(sb::ParamId::bodyHz, "G3").value() == Catch::Approx(196.0f).margin(0.01f));
    CHECK(read(sb::ParamId::shellTune, "+2.0 st") == 2.0f);
    CHECK(read(sb::ParamId::bodyPhase, "90\xc2\xb0") == 90.0f);
    CHECK(read(sb::ParamId::bodyFmRatio, "2.35x") == 2.35f);
    CHECK(read(sb::ParamId::shellOffsetMs, "+0.50 ms") == 0.5f);
    CHECK(read(sb::ParamId::outputDb, "-1.5 dB") == -1.5f);
    CHECK(read(sb::ParamId::drive, "20%").value() == Catch::Approx(0.2f));
    CHECK(read(sb::ParamId::bodyDecay, "1.2 s") == 1200.0f);
    CHECK(read(sb::ParamId::shellModel, "glass bell") == 5.0f);
    CHECK(read(sb::ParamId::limiter, "Off") == 0.0f);
    CHECK(read(sb::ParamId::bodyHz, "9 kHz") == 360.0f); // clamped to the range
    CHECK(!read(sb::ParamId::bodyHz, "loud"));
    CHECK(sb::formatValue(sb::spec(sb::ParamId::bodyHz), 185.0f) == "185 Hz F#3");
    CHECK(sb::formatValue(sb::spec(sb::ParamId::shellOffsetMs), 0.5f) == "+0.50 ms");
    CHECK(sb::formatValue(sb::spec(sb::ParamId::quality), 1.0f) == "4\xc3\x97");
}

TEST_CASE("Time parameters are what their text says", "[core]") {
    // Decays are the -60 dB point of their envelope: ln(1000) time constants.
    CHECK(sb::perf::bodyTauSeconds(1000.0, 0.0) * sb::kLn1000 == Catch::Approx(1.0));
    CHECK(sb::perf::shellTauSeconds(2000.0, 0.0, 0.0) * sb::kLn1000 == Catch::Approx(2.0));
    CHECK(sb::perf::wireTauSeconds(500.0, 0.0) * sb::kLn1000 == Catch::Approx(0.5));
    CHECK(sb::perf::duckTauSeconds(100.0) * sb::kLn1000 == Catch::Approx(0.1));
    // The drop's time is where its pitch offset has fallen to 1/1000 of the drop, whatever its curve; the curve
    // shapes the way there (50% an exponential, below it holding the pitch up longer, above it snapping down sooner).
    CHECK(sb::perf::dropSeconds(40.0, 0.0) == Catch::Approx(0.040));
    CHECK(sb::perf::dropSeconds(40.0, 1.0) == Catch::Approx(0.026)); // full Punch: x0.65
    CHECK(sb::perf::dropShapeExponent(0.5) == Catch::Approx(1.0));
    double before = 21.0;
    for (double curve : {0.0, 0.3, 0.5, 0.55, 1.0}) {
        const double shape = sb::perf::dropShapeExponent(curve);
        CHECK(sb::pitchOffsetSt(0.0, 20.0, 0.040, shape) == Catch::Approx(20.0));
        CHECK(sb::pitchOffsetSt(0.040, 20.0, 0.040, shape) == Catch::Approx(0.020).epsilon(1e-9));
        const double quarter = sb::pitchOffsetSt(0.010, 20.0, 0.040, shape);
        CHECK(quarter < before); // a higher curve is further down a quarter of the way in
        before = quarter;
    }
    CHECK(sb::pitchOffsetSt(0.010, 20.0, 0.040, 1.0) == Catch::Approx(20.0 * std::pow(1000.0, -0.25)));
    // Tight scales every decay by 2.45 at -100% and 1/2.45 at +100%.
    CHECK(sb::perf::decayScale(-1.0) == Catch::Approx(2.45));
    CHECK(sb::perf::decayScale(1.0) == Catch::Approx(1.0 / 2.45));
}

TEST_CASE("Modulation: sources, destinations and their timing come from the tables", "[core][modulation]") {
    CHECK(sb::kModSourceCount == 15);
    CHECK(!sb::modSourceInfo(sb::ModSource::env1).bipolar);
    CHECK(sb::modSourceInfo(sb::ModSource::lfo).bipolar);
    CHECK(sb::modSourceInfo(sb::ModSource::note).bipolar);
    CHECK(sb::modSourceInfo(sb::ModSource::random).bipolar);
    CHECK(!sb::modSourceInfo(sb::ModSource::velocity).bipolar);
    CHECK(sb::findModSource("Macro 8") == sb::ModSource::macro8);
    CHECK(sb::findModSource("Env 2") == sb::ModSource::env2);
    // Every continuous parameter but the macros, the modulators' own and the setup values is a destination.
    int continuous = 0;
    for (const auto& s : sb::kParams)
        continuous += s.kind == sb::ParamKind::continuous && s.group != sb::ParamGroup::macros &&
                              s.group != sb::ParamGroup::modulators && s.group != sb::ParamGroup::setup
                          ? 1
                          : 0;
    CHECK(sb::kModDestCount == continuous);
    for (const auto& d : sb::kModDests) {
        CAPTURE(sb::spec(d.param).key);
        CHECK(d.reach > 0.0);
        CHECK(!sb::destGroupName(d.param).empty());
    }
    CHECK(sb::modDestInfo(sb::destOf(sb::ParamId::strikePos)).timing == sb::ModTiming::hit);
    CHECK(sb::modDestInfo(sb::destOf(sb::ParamId::clickTone)).timing == sb::ModTiming::sample);
    CHECK(sb::modDestInfo(sb::destOf(sb::ParamId::roomAmt)).timing == sb::ModTiming::block);
    CHECK(sb::noteSourceValue(60.0) == 0.0);
    CHECK(sb::noteSourceValue(84.0) == 1.0);
    CHECK(sb::noteSourceValue(36.0) == -1.0);
    // A one-shot envelope plays its curve once over its time and holds its end.
    const auto curves = sb::defaultModCurves();
    CHECK(sb::envelopeValue(curves[0], sb::envelopePhase(0.0, 300.0)) == 1.0);
    CHECK(sb::envelopeValue(curves[0], sb::envelopePhase(0.31, 300.0)) == 0.0);
    CHECK(sb::envelopePhase(0.15, 300.0) == Catch::Approx(0.5));
}

TEST_CASE("An empty response map is bit-identical to no map for every source", "[core][modulation]") {
    hba::core::ModMapTables<sb::kModSlotCount> tables;
    sb::ModRoutes routes{};
    for (int s = 1; s < sb::kModSourceCount; ++s)
        routes[static_cast<std::size_t>(s)] = {static_cast<sb::ModSource>(s), sb::destOf(sb::ParamId::bodyHz), 0.613f};
    tables.build(routes, sb::kModSources);
    for (int s = 1; s < sb::kModSourceCount; ++s) {
        const auto& route = routes[static_cast<std::size_t>(s)];
        const bool bipolar = sb::kModSources[static_cast<std::size_t>(s)].bipolar;
        for (int i = 0; i <= 2000; ++i) {
            const double v = bipolar ? -1.0 + 0.001 * i : 0.0005 * i;
            sb::ModSourceValues values{};
            values[static_cast<std::size_t>(s)] = v;
            const double plain = v * static_cast<double>(route.amount);
            REQUIRE(hba::core::routeSend(route, values, sb::kModSources) == plain);
            REQUIRE(hba::core::routeSendTable(route, tables[static_cast<std::size_t>(s)], v) == plain);
        }
    }
}

TEST_CASE("Presets round-trip their parameters, macros, routes, maps and curves", "[core]") {
    sb::PresetData orig;
    orig.name = "Test Neuro Snare";
    orig.category = "Snare";
    orig.params.set(sb::ParamId::bodyHz, 196.0f);
    orig.params.set(sb::ParamId::shellModel, 1.0f);
    orig.params.set(sb::ParamId::drive, 0.64f);
    orig.params.set(sb::ParamId::shellInvert, 1.0f);
    orig.params.set(sb::ParamId::macro3, 0.25f);
    orig.params.set(sb::ParamId::lfoShape, 6.0f); // Custom: its curve is written
    orig.macroNames[2] = "Crack";
    orig.routes[0] = {sb::ModSource::macro3, sb::destOf(sb::ParamId::clickTone), 0.5f,
                      hba::dsp::maps::make({{0.0f, 0.0f}, {0.6f, 0.8f, 0.3f}, {1.0f, 1.0f}})};
    orig.routes[1] = {sb::ModSource::velocity, sb::destOf(sb::ParamId::bodyLevel), -0.25f};
    orig.curves[1] = hba::dsp::curves::make({{0.0f, 1.0f}, {0.4f, 0.2f, 0.5f}, {0.9f, 0.0f}});
    orig.curves[2] = hba::dsp::curves::triangle();

    const std::string json = sb::serialisePresetJson(orig);
    CHECK(json.find("\"version\": 3") != std::string::npos);
    std::string error;
    const auto parsed = sb::parsePresetJson(json, &error);
    INFO(error);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == orig.name);
    CHECK(parsed->params.real(sb::ParamId::bodyHz) == 196.0f);
    CHECK(parsed->params.choice(sb::ParamId::shellModel) == 1);
    CHECK(parsed->params.flag(sb::ParamId::shellInvert));
    CHECK(parsed->params.real(sb::ParamId::macro3) == 0.25f);
    CHECK(parsed->macroNames == orig.macroNames);
    CHECK(parsed->routes == orig.routes);
    CHECK(parsed->curves == orig.curves);

    // Sessions keep every slot in place; an unreadable map is read straight rather than losing the route.
    const auto routes = sb::parseRoutes(sb::serialiseRoutes(orig.routes));
    CHECK(routes == orig.routes);
    CHECK(!sb::parsePresetJson(R"({"name": "x", "bodyHz": "loud"})"));
    CHECK(!sb::parsePresetJson(R"({"name": "x", "noSuchParameter": 1})"));
}

TEST_CASE("Version 2 presets parse into today's parameters, sounding the same", "[core]") {
    const auto old = sb::parsePresetJson(R"({
        "format": "strike-body-preset", "version": 2, "name": "Old", "category": "Snare",
        "params": {"bodyHz": 185.0, "pitchCurve": 64.0, "pitchTime": 10.5, "bodyDecay": 146.0, "drive": 46.0,
                   "scoopAmt": -24.0, "wireDuckMs": 10.0, "macroPunch": 25.0, "macroTight": -50.0,
                   "keyTrack": "Kit Map", "chokeMode": "Poly 4x", "quality": "Ultra 8x"}})");
    REQUIRE(old.has_value());
    const auto& p = old->params;
    CHECK(p.real(sb::ParamId::bodyHz) == 185.0f);
    CHECK(p.real(sb::ParamId::pitchCurve) == 0.5f); // its exponential, which a curve then only steepened
    CHECK(p.real(sb::ParamId::drive) == Catch::Approx(0.46f));
    CHECK(p.real(sb::ParamId::scoopAmt) == Catch::Approx(-0.24f));
    CHECK(p.real(sb::ParamId::punch) == Catch::Approx(0.25f));
    CHECK(p.real(sb::ParamId::tight) == Catch::Approx(-0.5f));
    CHECK(p.choice(sb::ParamId::keyTrack) == 0);
    CHECK(p.choice(sb::ParamId::chokeMode) == static_cast<int>(sb::ChokeMode::poly4));
    CHECK(old->routes == sb::defaultRoutes()); // velocity still plays through Force
    // The time constants then decode to the same time constants now.
    CHECK(sb::perf::bodyTauSeconds(p.real(sb::ParamId::bodyDecay), 0.0) == Catch::Approx(0.146).epsilon(1e-7));
    CHECK(sb::perf::duckTauSeconds(p.real(sb::ParamId::wireDuckMs)) == Catch::Approx(0.010).epsilon(1e-7));
    // The drop then: exp(-t / 10.5 ms) raised to 1 + 2.4 x 64%, at -60 dB of its depth 28.6 ms in.
    CHECK(p.real(sb::ParamId::pitchTime) == Catch::Approx(10.5 * sb::kLn1000 / (1.0 + 2.4 * 0.64)).epsilon(1e-6));
    for (double t : {0.002, 0.010, 0.030})
        CHECK(sb::pitchOffsetSt(t, 20.0, sb::perf::dropSeconds(p.real(sb::ParamId::pitchTime), 0.0),
                                sb::perf::dropShapeExponent(p.real(sb::ParamId::pitchCurve))) ==
              Catch::Approx(20.0 * std::pow(std::exp(-t / 0.0105), 1.0 + 2.4 * 0.64)).epsilon(1e-5));
}

TEST_CASE("Every factory preset parses strictly, rests its macros, and is not a kick", "[core][presets]") {
    const std::filesystem::path dir{SB_PRESET_DIR};
    REQUIRE(std::filesystem::is_directory(dir));
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto preset = sb::parsePresetJson(text.str(), &error);
        CAPTURE(entry.path().filename().string(), error);
        REQUIRE(preset.has_value());
        CHECK(text.str().find("\"params\"") == std::string::npos); // flat
        CHECK(preset->category != "Kick");
        // Eight macros of its own (tools/assign_macros.py), each named in one word the macro bar shows whole, each
        // moving something, all resting at 0 so the preset plays as designed.
        for (int k = 0; k < sb::kMacroCount; ++k) {
            const auto& name = preset->macroNames[static_cast<std::size_t>(k)];
            CAPTURE(k, name);
            CHECK(preset->params.real(sb::macroParam(k)) == 0.0f);
            CHECK((!name.empty() && name.size() <= 9 && std::isupper(static_cast<unsigned char>(name.front())) != 0 &&
                   std::all_of(name.begin(), name.end(),
                               [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; })));
            const auto source = sb::macroSource(k);
            CHECK(std::any_of(preset->routes.begin(), preset->routes.end(),
                              [source](const sb::ModRoute& r) { return r.active() && r.source == source; }));
        }
        // Slot 0 holds the default Velocity -> Force route, and the player always has slots free.
        CHECK(preset->routes[0] == sb::velocityForceRoute());
        const auto used = std::count_if(preset->routes.begin(), preset->routes.end(),
                                        [](const sb::ModRoute& r) { return r.source != sb::ModSource::off; });
        CHECK(used <= sb::kModSlotCount - sb::kFreeSlotsInFactoryPresets);
        CHECK(preset->params.real(sb::ParamId::force) == 1.0f);
        CHECK(preset->params.real(sb::ParamId::ghostBelow) == 0.36f);
        ++count;
    }
    CHECK(count == 50);
}

TEST_CASE("All 6 physical modal geometries are finite and strictly positive", "[core]") {
    for (int m = 0; m < 6; ++m) {
        const auto& g = sb::modalGeometry(static_cast<sb::ShellModel>(m));
        REQUIRE(g.ratios[0] == Catch::Approx(1.0));
        for (int k = 0; k < sb::kModeCount; ++k) {
            REQUIRE(g.ratios[static_cast<std::size_t>(k)] >= 1.0);
            REQUIRE(g.gains[static_cast<std::size_t>(k)] > 0.0);
            REQUIRE(g.radialOrder[static_cast<std::size_t>(k)] >= 0.0);
            REQUIRE(g.radialOrder[static_cast<std::size_t>(k)] <= 1.0);
        }
    }
}

TEST_CASE("The five archetypes and parameter mutation stay strictly in bounds", "[core]") {
    for (sb::Archetype kind : sb::kArchetypes) {
        const auto recipe = sb::makeArchetypeRecipe(kind);
        REQUIRE(!recipe.name.empty());
        for (const auto& s : sb::paramSpecs()) {
            const float v = recipe.params.real(s.id);
            CAPTURE(recipe.name, s.key);
            REQUIRE(std::isfinite(v));
            REQUIRE(v >= s.min);
            REQUIRE(v <= s.max);
        }
    }

    const auto snare = sb::makeArchetypeRecipe(sb::Archetype::snare);
    std::mt19937 rngA(12345u);
    std::mt19937 rngB(12345u);
    const sb::Params mutA = sb::mutateParams(snare.params, rngA);
    const sb::Params mutB = sb::mutateParams(snare.params, rngB);
    bool anyChanged = false;
    for (const auto& s : sb::paramSpecs()) {
        const float va = mutA.real(s.id);
        REQUIRE(va == mutB.real(s.id)); // deterministic for identical RNG seed
        REQUIRE(va >= s.min);
        REQUIRE(va <= s.max);
        if (std::abs(va - snare.params.real(s.id)) > 1e-5f)
            anyChanged = true;
    }
    REQUIRE(anyChanged);
}

TEST_CASE("Force and Ghost below: what they are, and the default route that drives Force", "[core][modulation]") {
    const auto& force = sb::spec(sb::ParamId::force);
    CHECK(force.unit == sb::Unit::percent);
    CHECK(force.def == 1.0f);
    CHECK(force.automatable);
    CHECK(force.group == sb::ParamGroup::performance);
    const auto& info = sb::modDestInfo(sb::destOf(sb::ParamId::force));
    CHECK(info.scale == sb::ModScale::linear);
    CHECK(info.reach == 1.0);
    CHECK(info.timing == sb::ModTiming::hit);
    const auto& ghost = sb::spec(sb::ParamId::ghostBelow);
    CHECK(ghost.def == 0.36f);
    CHECK(!ghost.automatable);
    CHECK(!sb::modDestFor(sb::ParamId::ghostBelow));
    CHECK(static_cast<int>(sb::ParamId::force) == static_cast<int>(sb::ParamId::smack) + 1);

    // Full velocity sends 0; velocity v sends v - 1, so Force (1 at rest) plays v.
    const auto route = sb::velocityForceRoute();
    CHECK(sb::defaultRoutes()[0] == route);
    for (const double v : {0.25, 0.5, 0.75, 1.0}) {
        sb::ModSourceValues values{};
        values[static_cast<std::size_t>(sb::ModSource::velocity)] = v;
        CHECK(hba::core::applyModulation(
                  info, 1.0,
                  sb::modSums(sb::defaultRoutes(), values)[static_cast<std::size_t>(sb::destOf(sb::ParamId::force))]) ==
              v);
    }
    // A preset written without a matrix gets the default one; one with an empty matrix has none.
    CHECK(sb::parsePresetJson(R"({"name": "x"})")->routes == sb::defaultRoutes());
    CHECK(sb::parsePresetJson(R"({"name": "x", "modMatrix": []})")->routes == sb::ModRoutes{});
}

TEST_CASE("A preset that names a renamed choice by its old label loads as by its new one", "[core][preset]") {
    for (const auto& renamed : sb::kRenamedLabels) {
        INFO(renamed.was);
        int choices = 0;
        for (std::size_t i = 0; i < sb::kParams.size(); ++i) {
            const auto& s = sb::kParams[i];
            const auto at = std::find(s.choices.begin(), s.choices.end(), renamed.is);
            if (at == s.choices.end())
                continue;
            INFO(s.key);
            sb::PresetData preset;
            preset.name = "Renamed";
            preset.params.values[i] = static_cast<float>(at - s.choices.begin());
            const auto json = sb::serialisePresetJson(preset);
            auto old = hba::core::Json::parse(json);
            REQUIRE(hba::core::test::restoreOldLabel(old, s.key, renamed) == 1);
            const auto now = sb::parsePresetJson(json);
            const auto then = sb::parsePresetJson(old.dump());
            REQUIRE(now.has_value());
            REQUIRE(then.has_value());
            CHECK(now->params.values[i] == preset.params.values[i]);
            CHECK(then->params.values == now->params.values);
            ++choices;
        }
        CHECK(choices > 0);
    }
}
