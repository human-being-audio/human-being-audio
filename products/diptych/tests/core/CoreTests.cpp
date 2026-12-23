// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dp/circuit.h"
#include "dp/instrument.h"
#include "dp/modulation.h"
#include "dp/modulators.h"
#include "dp/params.h"
#include "dp/preset.h"
#include "dp/renamed.h"

#include <hl/params.h>
#include <hba/core/test/renamed.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {
using Complex = std::complex<double>;
using hba::dsp::FilterModel;

dp::Params withModels(FilterModel first, FilterModel second) {
    auto params = dp::Params::defaults();
    params[dp::ParamId::f1Model] = static_cast<float>(dp::modelChoice(first));
    params[dp::ParamId::f2Model] = static_cast<float>(dp::modelChoice(second));
    return params;
}
double dbOf(Complex h) { return 20.0 * std::log10(std::max(std::abs(h), 1.0e-12)); }
} // namespace

TEST_CASE("Parameter table maps, formats and parses every value back", "[core]") {
    for (int i = 0; i < dp::kParamCount; ++i) {
        const auto id = static_cast<dp::ParamId>(i);
        const auto& s = dp::spec(id);
        REQUIRE(dp::findParam(s.key) == id);
        const float norm = dp::toNormalised(s, s.def);
        REQUIRE(norm >= 0.0f);
        REQUIRE(norm <= 1.0f);
        REQUIRE(dp::fromNormalised(s, norm) == Catch::Approx(s.def).margin(1e-3f));
        // What a value shows reads back as the value it shows (typed in the editor or the host).
        for (const float t : {0.0f, 0.13f, 0.5f, 0.87f, 1.0f}) {
            const float v = dp::fromNormalised(s, t);
            const auto text = dp::formatValue(s, v);
            REQUIRE(!text.empty());
            const auto back = dp::parseValueText(s, text);
            CAPTURE(s.key, v, text);
            REQUIRE(back.has_value());
            REQUIRE(dp::formatValue(s, *back) == text);
        }
    }
    CHECK(dp::formatValue(dp::spec(dp::ParamId::f1Cutoff), 440.0f).rfind("440 Hz", 0) == 0);
    CHECK(dp::parseValueText(dp::spec(dp::ParamId::f1Cutoff), "2.4k") == Catch::Approx(2400.0f));
    CHECK(dp::parseValueText(dp::spec(dp::ParamId::f2Cutoff), "A4") == Catch::Approx(440.0f));
    CHECK(dp::parseValueText(dp::spec(dp::ParamId::envRelease), "0.5 s") == Catch::Approx(500.0f));
    CHECK(dp::parseValueText(dp::spec(dp::ParamId::quality), "8") == Catch::Approx(2.0f));
    CHECK(dp::parseValueText(dp::spec(dp::ParamId::routing), "mid/side") == Catch::Approx(3.0f));
    CHECK(dp::parseValueText(dp::spec(dp::ParamId::f1Model), "ladder 24") ==
          Catch::Approx(static_cast<float>(dp::modelChoice(FilterModel::ladder24))));
    CHECK(dp::formatValue(dp::spec(dp::ParamId::mod1Speed), 1.5f) == std::string("\xc3\x97") + "1.5");
}

TEST_CASE("Host order: eight macros first, a bank for each filter, 40 automatable, the rest setup", "[core]") {
    int automatable = 0;
    for (const auto& s : dp::kParams)
        automatable += s.automatable ? 1 : 0;
    CHECK(automatable == dp::kAutomatableCount);
    CHECK(automatable <= 64);
    CHECK(automatable % 8 == 0);
    for (int k = 0; k < dp::kMacroCount; ++k) {
        CHECK(static_cast<int>(dp::macroParam(k)) == k);
        CHECK(dp::spec(dp::macroParam(k)).def == 0.0f);
        CHECK_FALSE(dp::modDestFor(dp::macroParam(k)).has_value());
    }
    // The two filters' banks hold the same eight in the same order: Push shows them alike.
    for (int field = 0; field < dp::kFilterFieldCount; ++field) {
        const auto& first = dp::spec(dp::filterParam(0, static_cast<dp::FilterField>(field)));
        const auto& second = dp::spec(dp::filterParam(1, static_cast<dp::FilterField>(field)));
        CHECK(static_cast<int>(second.id) - static_cast<int>(first.id) == 8);
        CHECK(first.key.substr(2) == second.key.substr(2));
        CHECK(first.min == second.min);
        CHECK(first.max == second.max);
        CHECK(first.unit == second.unit);
    }
    CHECK_FALSE(dp::spec(dp::ParamId::quality).automatable);
    CHECK(dp::spec(dp::ParamId::mod4Speed).automatable);
}

TEST_CASE("A filter can be every model of the studio's catalogue but Thru, by name", "[core]") {
    CHECK(dp::kModelCount == 23);
    std::set<std::string_view> names;
    for (int i = 0; i < dp::kModelCount; ++i) {
        const auto model = dp::modelAt(i);
        CHECK(model != FilterModel::thru);
        CHECK(dp::modelChoice(model) == i);
        const auto name = dp::choices::model[static_cast<std::size_t>(i)];
        CHECK(name == hba::dsp::filterInfo(model).name);
        CHECK(hba::dsp::filterModelNamed(name, FilterModel::thru) == model);
        CHECK(names.insert(name).second);
    }
}

TEST_CASE("Key and Bend track a cutoff one semitone per semitone at +100%", "[core]") {
    auto params = dp::Params::defaults();
    params[dp::ParamId::f1Cutoff] = 261.6256f; // middle C
    dp::ModRoutes routes{};
    routes[0] = dp::makeRoute(dp::ModSource::key, dp::ParamId::f1Cutoff, dp::kKeyCutoffAmount);
    routes[1] = dp::makeRoute(dp::ModSource::bend, dp::ParamId::f1Cutoff, dp::kBendCutoffAmount);
    dp::ModSourceValues sources{};
    sources[static_cast<std::size_t>(dp::ModSource::key)] = dp::keySourceValue(69.0); // A above middle C
    const auto atA = dp::playedParams(params, dp::modSums(routes, sources));
    CHECK(atA[dp::ParamId::f1Cutoff] == Catch::Approx(440.0f).epsilon(1e-5));
    sources[static_cast<std::size_t>(dp::ModSource::bend)] = dp::bendSourceValue(-2.0);
    const auto bent = dp::playedParams(params, dp::modSums(routes, sources));
    CHECK(bent[dp::ParamId::f1Cutoff] == Catch::Approx(391.9954f).epsilon(1e-5)); // G
    // Before any note Key is 0: the cutoff where it is set.
    CHECK(dp::keySourceValue(dp::kKeyRootMidi) == 0.0);
    // The whole keyboard is inside Key's span.
    CHECK(dp::keySourceValue(0.0) == Catch::Approx(-60.0 / 96.0));
    CHECK(dp::keySourceValue(127.0) == Catch::Approx(67.0 / 96.0));
}

TEST_CASE("Routes with no response map play exactly what the source sends", "[core]") {
    auto params = dp::Params::defaults();
    dp::ModRoutes routes = dp::defaultRoutes();
    dp::ModSourceValues sources{};
    for (std::size_t s = 1; s < sources.size(); ++s)
        sources[s] = dp::kModSources[s].bipolar ? 0.37 - 0.05 * static_cast<double>(s) : 0.05 * static_cast<double>(s);
    std::array<float, dp::kModSlotCount> sends{};
    (void)dp::modSums(routes, sources, sends);
    for (std::size_t r = 0; r < routes.size(); ++r) {
        const auto& route = routes[r];
        const double expected =
            route.active() ? sources[static_cast<std::size_t>(route.source)] * static_cast<double>(route.amount) : 0.0;
        CHECK(static_cast<double>(sends[r]) == static_cast<double>(static_cast<float>(expected)));
    }
    const auto rest = dp::playedParams(params, dp::modSums(dp::ModRoutes{}, sources));
    CHECK(rest == params);
}

TEST_CASE("A route's via scales what it sends: a wheel that opens an LFO's depth", "[core]") {
    auto params = dp::Params::defaults();
    params[dp::ParamId::f1Cutoff] = 1000.0f;
    dp::ModRoutes routes{};
    routes[0] = dp::makeRoute(dp::ModSource::mod1, dp::ParamId::f1Cutoff, 0.125f, {}, dp::ModSource::wheel);
    dp::ModSourceValues sources{};
    sources[static_cast<std::size_t>(dp::ModSource::mod1)] = 1.0;
    const auto cutoffAt = [&](double wheel) {
        sources[static_cast<std::size_t>(dp::ModSource::wheel)] = wheel;
        return static_cast<double>(dp::playedParams(params, dp::modSums(routes, sources))[dp::ParamId::f1Cutoff]);
    };
    CHECK(cutoffAt(0.0) == Catch::Approx(1000.0));                  // wheel down: the LFO does nothing
    CHECK(cutoffAt(0.5) == Catch::Approx(1000.0 * std::sqrt(2.0))); // half: half an octave
    CHECK(cutoffAt(1.0) == Catch::Approx(2000.0));                  // full: the whole octave
}

TEST_CASE("Link carries Filter 2 by the interval Filter 1 is moved, and no further than the range", "[core]") {
    auto params = dp::Params::defaults();
    params[dp::ParamId::f1Cutoff] = 400.0f;
    params[dp::ParamId::f2Cutoff] = 1200.0f; // a twelfth above
    dp::ModRoutes routes{};
    routes[0] = dp::makeRoute(dp::ModSource::macro1, dp::ParamId::f1Cutoff, 0.25f); // two octaves at full
    dp::ModSourceValues sources{};
    sources[static_cast<std::size_t>(dp::ModSource::macro1)] = 0.5; // one octave
    const auto unlinked = dp::playedParams(params, dp::modSums(routes, sources));
    CHECK(unlinked[dp::ParamId::f1Cutoff] == Catch::Approx(800.0f));
    CHECK(unlinked[dp::ParamId::f2Cutoff] == Catch::Approx(1200.0f));

    params[dp::ParamId::link] = 1.0f;
    const auto linked = dp::playedParams(params, dp::modSums(routes, sources));
    CHECK(linked[dp::ParamId::f1Cutoff] == Catch::Approx(800.0f));
    CHECK(linked[dp::ParamId::f2Cutoff] == Catch::Approx(2400.0f));
    // Filter 2's own routes still move it, on top.
    routes[1] = dp::makeRoute(dp::ModSource::macro2, dp::ParamId::f2Cutoff, -0.125f);
    sources[static_cast<std::size_t>(dp::ModSource::macro2)] = 1.0;
    CHECK(dp::playedParams(params, dp::modSums(routes, sources))[dp::ParamId::f2Cutoff] == Catch::Approx(1200.0f));
    CHECK(dp::playedParams(params, dp::modSums(dp::ModRoutes{}, sources))[dp::ParamId::f2Cutoff] == 1200.0f);
    CHECK(dp::linkedCutoff(15000.0, 8000.0, 1000.0) == 20000.0);
    CHECK(dp::linkedCutoff(30.0, 100.0, 1000.0) == 20.0);
}

TEST_CASE("Balance leaves both filters whole at the centre and one alone at each end", "[core]") {
    CHECK(dp::lean(0.0).first == 1.0);
    CHECK(dp::lean(0.0).second == 1.0);
    CHECK(dp::lean(-1.0).first == 1.0);
    CHECK(dp::lean(-1.0).second == 0.0);
    CHECK(dp::lean(1.0).first == 0.0);
    CHECK(dp::lean(1.0).second == 1.0);
    CHECK(dp::lean(0.25).first == Catch::Approx(0.75));
    CHECK(dp::lean(-0.25).second == Catch::Approx(0.75));
}

TEST_CASE("Drive is clean at zero, straight to full scale, and never passes +6 dBFS", "[core]") {
    CHECK(dp::driveGain(0.0) == 1.0);
    CHECK(dp::driveMakeup(0.0) == 1.0);
    CHECK(20.0 * std::log10(dp::driveGain(1.0)) == Catch::Approx(dp::kDriveMaxDb));
    // A quiet signal comes up by the fifth of the drive that is not taken back.
    CHECK(20.0 * std::log10(dp::driveGain(1.0) * dp::driveMakeup(1.0)) == Catch::Approx(6.0));
    for (const double x : {-1.0, -0.5, -1.0e-3, 0.0, 0.25, 0.999, 1.0})
        CHECK(dp::driveShape(x) == x);
    double last = 1.0;
    for (double x = 1.0; x < 200.0; x *= 1.07) {
        const double y = dp::driveShape(x);
        CHECK(y >= last);
        CHECK(y <= dp::kDriveBound);
        CHECK(dp::driveShape(-x) == -y);
        last = y;
    }
    CHECK(dp::driveShape(1.0e6) == Catch::Approx(dp::kDriveBound));
}

TEST_CASE("Spread sets a filter's cutoff an octave apart where it plays in both channels", "[core]") {
    using R = dp::Routing;
    CHECK(dp::channelCutoff(1000.0, 1.0, R::serial, 0) == Catch::Approx(1000.0 / std::sqrt(2.0)));
    CHECK(dp::channelCutoff(1000.0, 1.0, R::serial, 1) == Catch::Approx(1000.0 * std::sqrt(2.0)));
    CHECK(dp::channelCutoff(1000.0, -1.0, R::parallel, 0) == Catch::Approx(1000.0 * std::sqrt(2.0)));
    CHECK(dp::channelCutoff(1000.0, 0.0, R::parallel, 1) == 1000.0);
    // One filter to a channel: nothing to set apart.
    CHECK(dp::channelCutoff(1000.0, 1.0, R::leftRight, 0) == 1000.0);
    CHECK(dp::channelCutoff(1000.0, 1.0, R::midSide, 1) == 1000.0);
    CHECK(dp::channelCutoff(18000.0, 1.0, R::serial, 1) == 20000.0);
}

TEST_CASE("The circuit's response is its filters' responses through the wiring", "[core]") {
    constexpr double rate = 192000.0;
    auto params = withModels(FilterModel::lp12, FilterModel::hp12);
    params[dp::ParamId::f1Cutoff] = 2000.0f;
    params[dp::ParamId::f1Res] = 0.4f;
    params[dp::ParamId::f2Cutoff] = 300.0f;
    params[dp::ParamId::f2Res] = 0.2f;
    params[dp::ParamId::f2Level] = -6.0f;

    const auto responseFor = [&](dp::Routing routing, float balance, auto&& check) {
        params[dp::ParamId::routing] = static_cast<float>(routing);
        params[dp::ParamId::balance] = balance;
        const dp::CircuitResponse response(dp::Circuit::of(params), rate);
        for (const double hz : {40.0, 300.0, 900.0, 2000.0, 7000.0, 16000.0})
            check(response, hz);
    };
    const auto near = [](Complex a, Complex b) { return std::abs(a - b) <= 1.0e-12 * (1.0 + std::abs(b)); };

    responseFor(dp::Routing::serial, 0.0f, [&](const dp::CircuitResponse& r, double hz) {
        CHECK(near(r.wet(0, hz), r.filter(0, 0, hz) * r.filter(1, 0, hz)));
        CHECK(near(r.total(1, hz), r.wet(1, hz)));
    });
    responseFor(dp::Routing::serial, -1.0f,
                [&](const dp::CircuitResponse& r, double hz) { CHECK(near(r.wet(0, hz), r.filter(0, 0, hz))); });
    responseFor(dp::Routing::serial, 1.0f,
                [&](const dp::CircuitResponse& r, double hz) { CHECK(near(r.wet(0, hz), r.filter(1, 0, hz))); });
    responseFor(dp::Routing::parallel, 0.0f, [&](const dp::CircuitResponse& r, double hz) {
        CHECK(near(r.wet(0, hz), r.filter(0, 0, hz) + r.filter(1, 0, hz)));
    });
    responseFor(dp::Routing::parallel, 0.5f, [&](const dp::CircuitResponse& r, double hz) {
        CHECK(near(r.wet(0, hz), 0.5 * r.filter(0, 0, hz) + r.filter(1, 0, hz)));
    });
    responseFor(dp::Routing::leftRight, 0.0f, [&](const dp::CircuitResponse& r, double hz) {
        CHECK(near(r.wet(0, hz), r.filter(0, 0, hz)));
        CHECK(near(r.wet(1, hz), r.filter(1, 1, hz)));
        CHECK(r.playsIn(0, 0));
        CHECK_FALSE(r.playsIn(0, 1));
    });
    responseFor(dp::Routing::midSide, -0.5f, [&](const dp::CircuitResponse& r, double hz) {
        CHECK(near(r.wet(0, hz), r.filter(0, 0, hz)));
        CHECK(near(r.wet(1, hz), 0.5 * r.filter(1, 1, hz)));
    });

    // The level and the drive are in a filter's own curve: -6 dB of level, and +6 dB at full drive.
    params[dp::ParamId::routing] = 0.0f;
    params[dp::ParamId::balance] = 0.0f;
    const double undriven = dbOf(dp::CircuitResponse(dp::Circuit::of(params), rate).filter(0, 0, 100.0));
    params[dp::ParamId::f1Drive] = 1.0f;
    {
        const dp::CircuitResponse r(dp::Circuit::of(params), rate);
        CHECK(dbOf(r.filter(0, 0, 100.0)) - undriven == Catch::Approx(6.0).margin(1.0e-6)); // over LP 12's own curve
        CHECK(dbOf(r.filter(1, 0, 16000.0)) == Catch::Approx(-6.0).margin(0.02));           // HP 12's
    }
    // A filter that is off: a wire in series, an open branch in parallel, the wire again when neither is on.
    params[dp::ParamId::f1Drive] = 0.0f;
    params[dp::ParamId::f1On] = 0.0f;
    {
        const dp::CircuitResponse serial(dp::Circuit::of(params), rate);
        CHECK(near(serial.wet(0, 900.0), serial.filter(1, 0, 900.0)));
        params[dp::ParamId::routing] = static_cast<float>(dp::Routing::parallel);
        const dp::CircuitResponse parallel(dp::Circuit::of(params), rate);
        CHECK(near(parallel.wet(0, 900.0), parallel.filter(1, 0, 900.0)));
        params[dp::ParamId::f2On] = 0.0f;
        const dp::CircuitResponse neither(dp::Circuit::of(params), rate);
        CHECK(near(neither.wet(0, 900.0), Complex{1.0, 0.0}));
    }
    // Mix and the gains: the dry signal beside the circuit.
    params = withModels(FilterModel::lp24, FilterModel::notch);
    params[dp::ParamId::mix] = 0.25f;
    params[dp::ParamId::outputGain] = -3.0f;
    params[dp::ParamId::inputGain] = 2.0f;
    {
        const dp::CircuitResponse r(dp::Circuit::of(params), rate);
        // Input's gain reaches the circuit only; Output's what leaves, dry and wet alike.
        const double in = std::pow(10.0, 2.0 / 20.0), out = std::pow(10.0, -3.0 / 20.0);
        CHECK(near(r.total(0, 500.0), out * (0.25 * in * r.wet(0, 500.0) + 0.75)));
    }
    // The shifter is not a filter: with it in the circuit there is no curve to draw.
    params = withModels(FilterModel::freqShift, FilterModel::lp12);
    {
        const dp::CircuitResponse r(dp::Circuit::of(params), rate);
        CHECK_FALSE(r.hasResponse(0));
        CHECK(r.hasResponse(1));
        CHECK_FALSE(r.drawable(0));
        params[dp::ParamId::f1On] = 0.0f;
        const dp::CircuitResponse off(dp::Circuit::of(params), rate);
        CHECK(off.drawable(0));
    }
}

TEST_CASE("Preset JSON round-trips parameters, routes with maps and vias, macro names and curves", "[core]") {
    dp::Preset p;
    p.name = "Roundtrip";
    p.category = "Sweep";
    p.params[dp::ParamId::f1Cutoff] = 777.0f;
    p.params[dp::ParamId::f2Model] = static_cast<float>(dp::modelChoice(FilterModel::combNeg));
    p.params[dp::ParamId::routing] = static_cast<float>(dp::Routing::midSide);
    p.params[dp::ParamId::link] = 1.0f;
    p.params[dp::ParamId::mod1Shape] = static_cast<float>(dp::ModShape::custom);
    p.curves[0] = hba::dsp::curves::triangle();
    p.routes = {};
    p.routes[0] = dp::makeRoute(dp::ModSource::mod1, dp::ParamId::f1Cutoff, 0.25f, {}, dp::ModSource::wheel);
    p.routes[1] = dp::makeRoute(dp::ModSource::macro3, dp::ParamId::f2Res, -0.5f,
                                hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                      {0.5f, 0.75f, 0.0f, hba::dsp::Segment::line},
                                                      {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}));
    p.macroNames = {"Open", "Bite", "Push", "", "", "", "", "Dry"};

    const auto text = dp::serialisePreset(p);
    // A model is written by its name, a route's via by its source's.
    CHECK(text.find("\"f2Model\": \"Comb-\"") != std::string::npos);
    CHECK(text.find("\"via\": \"Wheel\"") != std::string::npos);
    std::string err;
    const auto loaded = dp::parsePreset(text, &err);
    CAPTURE(err);
    REQUIRE(loaded.has_value());
    CHECK(loaded->name == "Roundtrip");
    CHECK(loaded->params[dp::ParamId::f1Cutoff] == Catch::Approx(777.0f).margin(1e-3f));
    CHECK(dp::modelAt(loaded->params.choice(dp::ParamId::f2Model)) == FilterModel::combNeg);
    CHECK(loaded->params.on(dp::ParamId::link));
    CHECK(loaded->curves[0] == p.curves[0]);
    CHECK(loaded->routes == p.routes);
    CHECK(loaded->routes[0].via == dp::ModSource::wheel);
    CHECK(loaded->macroNames == p.macroNames);
    // Not a preset, a model the catalogue does not have, a via that is no source.
    CHECK_FALSE(dp::parsePreset(R"({"name": "Old", "f1Cutoff": 400})").has_value());
    CHECK_FALSE(dp::parsePreset(R"({"version": 1, "params": {"f1Model": "Brickwall 96"}})").has_value());
    CHECK_FALSE(
        dp::parsePreset(
            R"({"version": 1, "params": {}, "modMatrix": [{"source": "Mod 1", "dest": "f1Cutoff", "amount": 0.5, "via": "Nobody"}]})")
            .has_value());
    CHECK(dp::parseRoutes(dp::serialiseRoutes(p.routes)) == p.routes);
    CHECK(dp::parseMacroNames(dp::serialiseMacroNames(p.macroNames)) == p.macroNames);
}

TEST_CASE("Instrument choices name the native Nitride and Kymogram models in playback order", "[core]") {
    constexpr auto& nitride = dp::kNitrideModels;
    const auto& names = dp::choices::instrument;
    REQUIRE(names.size() == 1 + nitride.size() + vn::zplane::kModels.size());
    CHECK(names.front() == "Studio");
    for (std::size_t i = 0; i < nitride.size(); ++i)
        CHECK(names[1 + i] == hl::choices::filt1Model[static_cast<std::size_t>(nitride[i])]);
    for (std::size_t i = 0; i < vn::zplane::kModels.size(); ++i)
        CHECK(names[1 + nitride.size() + i] == vn::zplane::kModels[i].name);
}

TEST_CASE("Instrument filters travel by name and leave Studio preset bytes alone", "[core][preset]") {
    constexpr auto first = dp::instrumentParam(0);
    constexpr auto second = dp::instrumentParam(1);
    const auto classic = dp::parsePreset(R"({"version":1,"params":{"f1Model":"Comb+","f2Model":"Notch"}})");
    REQUIRE(classic);
    CHECK(classic->params.choice(first) == 0);
    CHECK(classic->params.choice(second) == 0);
    CHECK(dp::serialisePreset(*classic).find("Instrument") == std::string::npos);
    const auto choices = dp::spec(first).choices;
    for (std::size_t i = 1; i < choices.size(); ++i) {
        CAPTURE(choices[i]);
        auto preset = *classic;
        preset.params[first] = static_cast<float>(i);
        preset.params[second] = static_cast<float>(choices.size() - i);
        const auto text = dp::serialisePreset(preset);
        CHECK(text.find("\"f1Instrument\": \"" + std::string(choices[i]) + "\"") != std::string::npos);
        const auto loaded = dp::parsePreset(text);
        REQUIRE(loaded);
        CHECK(loaded->params == preset.params);
    }
    CHECK_FALSE(dp::parsePreset(R"({"version":1,"params":{"f1Instrument":"Missing"}})"));
}

TEST_CASE("Every factory preset loads with eight named macros, its expression routes and free slots", "[core]") {
    std::set<std::string> names;
    std::set<dp::MacroNames> performances;
    std::set<std::string> firstMoves;
    std::set<int> instruments;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(DP_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto preset = dp::parsePreset(text.str(), &error);
        CAPTURE(entry.path().filename().string(), error);
        REQUIRE(preset.has_value());
        ++count;
        CHECK(names.insert(preset->name).second);
        CHECK(performances.insert(preset->macroNames).second);
        dp::ModRoutes first{};
        std::copy_if(preset->routes.begin(), preset->routes.end(), first.begin(), [](const dp::ModRoute& r) {
            return r.active() && (r.source == dp::ModSource::macro1 || r.via == dp::ModSource::macro1);
        });
        CHECK(firstMoves.insert(dp::serialiseRoutes(first)).second);
        if (preset->name == "Init") {
            CHECK(preset->routes == dp::defaultRoutes());
            CHECK(preset->macroNames == dp::defaultMacroNames());
        }
        if (preset->params.on(dp::ParamId::f1On))
            instruments.insert(preset->params.choice(dp::ParamId::f1Instrument));
        // What the file holds is what the product would write: nothing dropped, nothing misspelt.
        CHECK(dp::serialisePreset(*preset) == text.str());
        for (int k = 0; k < dp::kMacroCount; ++k) {
            CHECK(!preset->macroNames[static_cast<std::size_t>(k)].empty());
            CHECK(preset->params[dp::macroParam(k)] == 0.0f);
            const bool routed = std::any_of(preset->routes.begin(), preset->routes.end(), [k](const dp::ModRoute& r) {
                // It moves something itself, or scales how far another source does.
                return r.active() && (r.source == dp::macroSource(k) || r.via == dp::macroSource(k));
            });
            CHECK(routed);
        }
        const auto used = std::count_if(preset->routes.begin(), preset->routes.end(),
                                        [](const dp::ModRoute& r) { return r.active(); });
        INFO("a factory preset leaves the player at least 4 free routes: move some of its routes to the macros");
        CHECK(used <= dp::kModSlotCount - 4);
    }
    CHECK(count == 100);
    for (int i = 1; i < dp::kInstrumentCount; ++i) {
        CAPTURE(dp::choices::instrument[static_cast<std::size_t>(i)]);
        CHECK(instruments.contains(i));
    }
}

TEST_CASE("A preset that names a renamed choice by its old label loads as by its new one", "[core][preset]") {
    for (const auto& renamed : dp::kRenamedLabels) {
        INFO(renamed.was);
        int choices = 0;
        for (std::size_t i = 0; i < dp::kParams.size(); ++i) {
            const auto& s = dp::kParams[i];
            const auto at = std::find(s.choices.begin(), s.choices.end(), renamed.is);
            if (at == s.choices.end())
                continue;
            INFO(s.key);
            dp::Preset preset;
            preset.name = "Renamed";
            preset.params.values[i] = static_cast<float>(at - s.choices.begin());
            const auto json = dp::serialisePreset(preset);
            auto old = hba::core::Json::parse(json);
            REQUIRE(hba::core::test::restoreOldLabel(old, s.key, renamed) == 1);
            const auto now = dp::parsePreset(json);
            const auto then = dp::parsePreset(old.dump());
            REQUIRE(now.has_value());
            REQUIRE(then.has_value());
            CHECK(now->params.values[i] == preset.params.values[i]);
            CHECK(then->params.values == now->params.values);
            ++choices;
        }
        CHECK(choices > 0);
    }
}
