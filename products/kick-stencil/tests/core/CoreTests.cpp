// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dt/kick.h"
#include "dt/modulation.h"
#include "dt/modulators.h"
#include "dt/params.h"
#include "dt/pattern.h"
#include "dt/preset.h"
#include "dt/shaper.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

using Catch::Approx;

TEST_CASE("Kick Stencil parameter table round-trips normalised values and formats cleanly", "[core]") {
    for (const auto& s : dt::kParamSpecs) {
        const float n = dt::toNormalised(s, s.def);
        CHECK(n >= 0.0f);
        CHECK(n <= 1.0f);
        CHECK(dt::fromNormalised(s, n) == Approx(s.def).epsilon(1e-4).margin(1e-4));
        CHECK(!dt::formatValue(s, s.def).empty());
    }
    CHECK(dt::noteNameForHz(55.0f) == "A1");
    CHECK(dt::formatValue(dt::spec(dt::ParamId::tuneHz), 55.0f).find("A1") != std::string::npos);
}

TEST_CASE("The table follows the kit's conventions: macros first, kit skew, units, at most 64 automatable",
          "[core][params]") {
    int automatable = 0;
    for (const auto& s : dt::kParamSpecs) {
        automatable += s.automatable ? 1 : 0;
        if (s.kind == dt::ParamKind::continuous)
            CHECK(s.unit != dt::Unit::none);
    }
    CHECK(automatable == 64);
    for (int k = 0; k < dt::kMacroCount; ++k) {
        const auto& s = dt::spec(dt::macroParam(k));
        CHECK(static_cast<int>(s.id) == k);
        CHECK(s.key == "macro" + std::to_string(k + 1));
        CHECK(s.automatable);
        CHECK(s.unit == dt::Unit::percent);
    }
    // Setup choices are not automated.
    for (const auto id : {dt::ParamId::keyTrack, dt::ParamId::chokeMode, dt::ParamId::zeroCross,
                          dt::ParamId::headroomMode, dt::ParamId::quality, dt::ParamId::refBassMode,
                          dt::ParamId::seqRun, dt::ParamId::seqSteps, dt::ParamId::seqRate})
        CHECK_FALSE(dt::spec(id).automatable);
    // Frequencies and times that span decades are logarithmic: the middle of the travel is the geometric mean.
    for (const auto id : {dt::ParamId::tuneHz, dt::ParamId::lengthMs, dt::ParamId::beaterTone, dt::ParamId::noiseHz,
                          dt::ParamId::fmDecayMs, dt::ParamId::disperseHz, dt::ParamId::cavityHz}) {
        const auto& s = dt::spec(id);
        CHECK(s.skew == 0.0f);
        CHECK(dt::fromNormalised(s, 0.5f) == Approx(std::sqrt(s.min * s.max)).epsilon(1e-4));
    }
    // "%" is stored 0..1 and shown x100.
    CHECK(dt::formatValue(dt::spec(dt::ParamId::punchAmt), 0.62f) == "62%");
    CHECK(dt::formatValue(dt::spec(dt::ParamId::envAttack), 0.18f) == "+18%");
    // The same words as Strike Body; Quality names the factor it runs.
    CHECK(dt::choices::keyTrack[0] == "Kit");
    CHECK(dt::choices::keyTrack[1] == "Chromatic");
    CHECK(dt::choices::chokeMode[1] == "Split Sub");
    CHECK(dt::choices::quality[2] == "16\xc3\x97");
    CHECK(dt::kQualityFactors[2] == 16);
}

TEST_CASE("Every value reads back the way it is written, through the shared parser", "[core][params]") {
    for (const auto& s : dt::kParamSpecs) {
        CAPTURE(s.key);
        for (const float t : {0.0f, 0.13f, 0.5f, 0.77f, 1.0f}) {
            const float real = s.kind == dt::ParamKind::continuous ? dt::fromNormalised(s, t)
                                                                   : std::round(s.min + t * (s.max - s.min));
            const std::string text = dt::formatValue(s, real);
            CAPTURE(text);
            const auto parsed = dt::parseValueText(s, text);
            REQUIRE(parsed.has_value());
            // Formatting what parsing returns gives the same text (the text never moves).
            CHECK(dt::formatValue(s, *parsed) == text);
        }
    }
    // Typed forms.
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::beaterTone), "2.4k") == Approx(2400.0f));
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::lengthMs), "0.5 s") == Approx(500.0f));
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::outputDb), "-3 dB") == Approx(-3.0f));
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::punchAmt), "40") == Approx(0.40f));
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::tuneHz), "A1") == Approx(55.0f).margin(1e-3f));
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::fmRatio), "x2.5") == Approx(2.5f));
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::phaseRotate), "90deg") == Approx(90.0f));
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::shaperType), "asym 4:1") == Approx(8.0f));
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::limitOn), "Off") == Approx(0.0f));
    // Clamped to the range; nothing for nonsense.
    CHECK(*dt::parseValueText(dt::spec(dt::ParamId::tuneHz), "9k") == Approx(120.0f));
    CHECK_FALSE(dt::parseValueText(dt::spec(dt::ParamId::tuneHz), "loud").has_value());
    CHECK_FALSE(dt::parseValueText(dt::spec(dt::ParamId::tuneHz), "3 ms").has_value());
}

TEST_CASE("Destinations come from the table, with their scale, reach, timing and group", "[core][modulation]") {
    int routed = 0;
    for (const auto& s : dt::kParamSpecs) {
        const auto dest = dt::modDestFor(s.id);
        if (!dest)
            continue;
        ++routed;
        const auto& info = dt::modDestInfo(*dest);
        CHECK(info.param == s.id);
        CHECK(s.kind == dt::ParamKind::continuous);
        CHECK(info.min == Approx(s.min));
        CHECK(info.max == Approx(s.max));
    }
    CHECK(routed == dt::kModDestCount);
    using T = dt::ModTiming;
    CHECK(dt::modDestInfo(*dt::modDestFor(dt::ParamId::lengthMs)).timing == T::hit);
    CHECK(dt::modDestInfo(*dt::modDestFor(dt::ParamId::beaterTone)).timing == T::sample);
    CHECK(dt::modDestInfo(*dt::modDestFor(dt::ParamId::outputDb)).timing == T::block);
    CHECK(dt::destGroup(dt::ParamId::tuneHz) == dt::DestGroup::core);
    CHECK(dt::destGroup(dt::ParamId::noiseHz) == dt::DestGroup::impact);
    CHECK(dt::destGroup(dt::ParamId::boxCutDb) == dt::DestGroup::shape);
    CHECK(dt::destGroup(dt::ParamId::disperseHz) == dt::DestGroup::master);
    // An octave destination moves in octaves: a full Velocity route on Beater tone halves it.
    const auto& beater = dt::modDestInfo(*dt::modDestFor(dt::ParamId::beaterTone));
    CHECK(hba::core::applyModulation(beater, 4000.0, -0.5) == Approx(2000.0));
}

TEST_CASE("An empty response map is bit-identical to no map, through the exact and the table path",
          "[core][modulation]") {
    hba::core::ModMapTables<dt::kModSlotCount> tables;
    for (int s = 1; s < dt::kModSourceCount; ++s) {
        const auto source = static_cast<dt::ModSource>(s);
        dt::ModRoute route;
        route.source = source;
        route.dest = *dt::modDestFor(dt::ParamId::clickAmt);
        route.amount = -0.37f;
        dt::ModRoutes routes{};
        routes[0] = route;
        tables.build(routes, dt::kModSources);
        const bool bipolar = dt::modSourceInfo(source).bipolar;
        for (const double v : {-1.0, -0.731, -0.2, 0.0, 0.013, 0.5, 0.9999, 1.0}) {
            if (!bipolar && v < 0.0)
                continue;
            dt::ModSourceValues values{};
            values[static_cast<std::size_t>(s)] = v;
            const double plain = v * static_cast<double>(route.amount);
            CHECK(dt::routeSend(route, values) == plain);
            CHECK(hba::core::routeSendTable(route, tables[0], v) == plain);
        }
    }
}

TEST_CASE("The default routes are 1.x's velocity laws, silent at full velocity", "[core][modulation]") {
    const auto routes = dt::defaultRoutes();
    auto values = dt::restingSources(dt::Params::defaults(), 1.0);
    const auto full = dt::modulated(dt::Params::defaults(), routes, values);
    CHECK(full[dt::ParamId::force] == 1.0f);
    CHECK(full[dt::ParamId::beaterTone] == dt::spec(dt::ParamId::beaterTone).def);
    CHECK(full[dt::ParamId::noiseHz] == dt::spec(dt::ParamId::noiseHz).def);
    // 1.x: velPunch = (1 - v) + v (0.45 + 0.55 velocity), beater x(0.65 + 0.65 velocity), noise x(0.55 + 0.65
    // velocity), each relative to what a full-velocity hit played.
    for (const double velocity : {0.05, 0.3, 0.6, 0.96}) {
        values = dt::restingSources(dt::Params::defaults(), velocity);
        const auto p = dt::modulated(dt::Params::defaults(), routes, values);
        const double oldPunch = (1.0 - 0.55) + 0.55 * (0.45 + 0.55 * velocity);
        CHECK(p[dt::ParamId::force] == Approx(oldPunch).margin(1e-6));
        // The tones move by octaves now (log-linear in velocity) where 1.x moved them linearly: the ends match.
        CHECK(std::log2(p[dt::ParamId::beaterTone] / 4160.0f) == Approx(-(1.0 - velocity)).margin(1e-5));
    }
    values = dt::restingSources(dt::Params::defaults(), 0.0);
    const auto soft = dt::modulated(dt::Params::defaults(), routes, values);
    CHECK(soft[dt::ParamId::beaterTone] == Approx(4160.0f * 0.5f).epsilon(1e-5));
    CHECK(soft[dt::ParamId::noiseHz] == Approx(5280.0f * 0.55f / 1.2f).epsilon(1e-5));
}

TEST_CASE("Kick Stencil preset JSON round-trips params, macros, routes with maps, curves, splines, kit and pattern",
          "[core][presets]") {
    dt::Preset orig;
    orig.name = "Reference Test Kick";
    orig.category = "Neurofunk";
    orig.params[dt::ParamId::tuneHz] = 49.0f;
    orig.params[dt::ParamId::macro3] = 0.25f;
    orig.params[dt::ParamId::coreTopology] = static_cast<float>(dt::CoreTopology::membrane);
    orig.params[dt::ParamId::shaperType] = static_cast<float>(dt::ShaperType::asym);
    orig.params[dt::ParamId::zeroCross] = 1.0f;
    hba::dsp::insertEnvelopeNode(orig.pitchCurve, 0.42f, 0.24f, -0.3f, hba::dsp::EnvSegment::exp);
    orig.pattern.slots[2].tuneOffsetSt = 2.5f;
    orig.pattern.steps[4] = {104, 1, 2};
    orig.routes[5].source = dt::ModSource::env1;
    orig.routes[5].dest = *dt::modDestFor(dt::ParamId::tuneHz);
    orig.routes[5].amount = 0.33f;
    orig.routes[5].map = hba::dsp::maps::make({{0.0f, -0.5f, 0.2f, hba::dsp::Segment::smooth}, {1.0f, 1.0f}});
    orig.macroNames[2] = "Boom";
    orig.curves[1] = hba::dsp::curves::make({{0.0f, 0.5f}, {0.3f, -0.25f, 0.4f}});

    const std::string json = dt::serializePreset(orig);
    std::string err;
    const auto parsed = dt::parsePreset(json, &err);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == orig.name);
    CHECK(parsed->params.values == orig.params.values);
    CHECK(parsed->pitchCurve == orig.pitchCurve);
    CHECK(parsed->pattern == orig.pattern);
    CHECK(parsed->macroNames == orig.macroNames);
    CHECK(parsed->curves == orig.curves);
    // A preset keeps only the active routes, in order.
    CHECK(parsed->routes[3] == orig.routes[5]);
    CHECK(parsed->routes[0] == orig.routes[0]);
    // The text is clean: floats as their shortest form.
    CHECK(json.find("\"tuneHz\": 49.0") != std::string::npos);
    CHECK(json.find("0.62000") == std::string::npos);

    // Sessions keep every slot in place.
    const auto routes = dt::parseRoutes(dt::serializeRoutes(orig.routes));
    CHECK(routes == orig.routes);
    CHECK(*dt::parseMacroNames(dt::serializeMacroNames(orig.macroNames)) == orig.macroNames);
    CHECK(*dt::parseModCurves(dt::serializeModCurves(orig.curves)) == orig.curves);
    // An unreadable session matrix plays the default routes rather than none.
    CHECK(dt::parseRoutes("[{\"source\": \"Velo") == dt::defaultRoutes());

    CHECK_FALSE(dt::parsePreset(R"({"modMatrix": [{"source": "Nope", "dest": "tuneHz", "amount": 1}]})").has_value());

    // A session's curves and pattern stand alone, with none of the routes or curves kept beside them.
    dt::Patch patch;
    patch.pitchCurve = orig.pitchCurve;
    patch.pattern = orig.pattern;
    const std::string envelopes = dt::serializeEnvelopesAndPattern(patch);
    CHECK(envelopes.find("modMatrix") == std::string::npos);
    CHECK(envelopes.find("env1Curve") == std::string::npos);
    const auto kept = dt::parseEnvelopesAndPattern(envelopes);
    REQUIRE(kept.has_value());
    CHECK(*kept == patch);
    // The whole preset an older session kept there gives its curves and pattern, even past a route this
    // version cannot read.
    const auto older = dt::parseEnvelopesAndPattern(
        R"({"modMatrix": [{"source": "Nope", "dest": "tuneHz", "amount": 1}], "steps": [{"i": 3, "v": 90}]})");
    REQUIRE(older.has_value());
    CHECK(older->pattern.steps[3].velocity == 90);
    CHECK(dt::parseEnvelopesAndPattern(json)->pitchCurve == orig.pitchCurve);
    CHECK_FALSE(dt::parseEnvelopesAndPattern("[1, 2]").has_value());
    CHECK_FALSE(dt::parseEnvelopesAndPattern("{\"steps\": ").has_value());
}

TEST_CASE("A Kick Stencil 1.x preset loads with its velocity laws as routes and its decays as times",
          "[core][presets]") {
    const auto old = dt::parsePreset(R"({
        "name": "Old", "tuneHz": 50.0, "beaterTone": 3000.0, "noiseHz": 4000.0, "fmDecayMs": 10.0,
        "noiseDecayMs": 15.0, "velToPunch": 0.4, "shaperType": "Tape", "quality": "4×", "keyTrack": "Kit"
    })");
    REQUIRE(old.has_value());
    CHECK(old->params[dt::ParamId::beaterTone] == Approx(3900.0f));
    CHECK(old->params[dt::ParamId::noiseHz] == Approx(4800.0f));
    CHECK(old->params[dt::ParamId::fmDecayMs] == Approx(69.0776f).epsilon(1e-5));
    CHECK(old->params[dt::ParamId::noiseDecayMs] == Approx(103.616f).epsilon(1e-5));
    CHECK(old->params[dt::ParamId::force] == 1.0f);
    REQUIRE(old->routes[0].active());
    CHECK(old->routes[0].source == dt::ModSource::velocity);
    CHECK(dt::modDestInfo(old->routes[0].dest).param == dt::ParamId::force);
    CHECK(old->routes[0].amount == Approx(0.22f));
    CHECK(dt::modDestInfo(old->routes[1].dest).param == dt::ParamId::beaterTone);
    CHECK(dt::modDestInfo(old->routes[2].dest).param == dt::ParamId::noiseHz);
    CHECK_FALSE(old->routes[3].active());
    // A 1.x preset with Vel Punch at 0 has no Force route.
    const auto none = dt::parsePreset(R"({"velToPunch": 0.0})");
    REQUIRE(none.has_value());
    CHECK(dt::modDestInfo(none->routes[0].dest).param == dt::ParamId::beaterTone);
}

TEST_CASE("The envelopes are one-shots: they hold their ends", "[core][modulators]") {
    const auto curves = dt::defaultModCurves();
    auto p = dt::Params::defaults();
    p[dt::ParamId::env1Time] = 100.0f;
    CHECK(dt::envPhase(0.0, 100.0) == 0.0);
    CHECK(dt::envPhase(0.05, 100.0) == Approx(0.5));
    CHECK(dt::envPhase(5.0, 100.0) < 1.0);
    CHECK(dt::envSend(p, curves, 0, 0.0) == Approx(1.0));
    // Past its last point a one-shot holds it, rather than wrapping back to its start.
    CHECK(dt::envSend(p, curves, 0, 10.0) == Approx(0.0).margin(1e-6));
    CHECK(hba::dsp::evaluateOneShot(curves[1], 0.9) == Approx(0.0));
    p[dt::ParamId::env1Depth] = -0.5f;
    CHECK(dt::envSend(p, curves, 0, 0.0) == Approx(-0.5));
}

TEST_CASE("The shaper's static transfer is the identity at zero drive and bounded at full drive", "[core][shaper]") {
    for (int t = 0; t < static_cast<int>(dt::choices::shaperType.size()); ++t) {
        const auto type = static_cast<dt::ShaperType>(t);
        for (const double x : {-1.0, -0.3, 0.0, 0.2, 0.9})
            CHECK(dt::shaper::transfer(type, x, 0.0, 0.8) == Approx(x).margin(1e-12));
        for (const double x : {-1.2, -0.5, 0.5, 1.2})
            CHECK(std::abs(dt::shaper::transfer(type, x, 1.0, 0.8)) < 1.5);
    }
    // Tape is the soft clipper with its knee at 0.55.
    CHECK(dt::shaper::curve(dt::ShaperType::tape, 0.9, 0.0, 0.0) == hba::dsp::softClip(0.9, 0.55, 1.0));
    CHECK(dt::shaper::stage(dt::ShaperType::hard).model == hba::dsp::ShaperModel::clip);
}

TEST_CASE("The kick's formulas: sweep, length, box depth, ceiling", "[core][kick]") {
    CHECK(dt::kick::sweepOctaves(0.65, 0.62, 1.0) == Approx((2.2 + 5.6 * 0.65) * (0.55 + 0.65 * 0.62)));
    CHECK(dt::kick::hitLengthSec(145.0, 1.0, 1.0, 0.35) == Approx(0.145 * (1.0 - 0.42 * 0.35)));
    CHECK(dt::kick::hitLengthSec(900.0, 2.0, 1.0, 0.0) == Approx(1.4));
    CHECK(dt::kick::boxCutDepthDb(3.5, 0.4) == Approx(4.5));
    CHECK(dt::kick::ceilingTransfer(0.5, -0.3, true) == 0.5);
    CHECK(dt::kick::ceilingTransfer(10.0, -0.3, true) <= hba::dsp::dbToGain(-0.3));
    CHECK(dt::kick::ceilingTransfer(1.0, -0.3, true) < hba::dsp::dbToGain(-0.3));
    CHECK(dt::kick::ceilingTransfer(10.0, -0.3, false) == Approx(1.15).margin(1e-6));
    // Decay times are times to -60 dB.
    CHECK(std::exp(-100.0 / dt::kick::decayTau(100.0)) == Approx(0.001));
}

TEST_CASE("Every 1.x decay time constant fits 2.0's range as its time to -60 dB", "[core][presets]") {
    const auto longest = dt::parsePreset(R"({"fmDecayMs": 65.0, "noiseDecayMs": 120.0})");
    REQUIRE(longest.has_value());
    CHECK(longest->params[dt::ParamId::fmDecayMs] == Approx(65.0f * dt::legacy::kDecayToT60));
    CHECK(longest->params[dt::ParamId::noiseDecayMs] == Approx(120.0f * dt::legacy::kDecayToT60));
}

TEST_CASE("Every factory preset carries eight macros of its own, at rest, with three slots free", "[core][presets]") {
    // tools/assign_macros.py writes them: each named in one word the macro bar shows whole, each moving something,
    // all resting at 0 so the kick plays as designed, after the preset's own velocity routes.
    const std::filesystem::path dir{DT_PRESET_DIR};
    REQUIRE(std::filesystem::is_directory(dir));
    std::set<std::string> signatures;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto preset = dt::parsePreset(text.str(), &error);
        CAPTURE(entry.path().filename().string(), error);
        REQUIRE(preset.has_value());
        for (int k = 0; k < dt::kMacroCount; ++k) {
            const auto& name = preset->macroNames[static_cast<std::size_t>(k)];
            CAPTURE(k, name);
            CHECK(preset->params[dt::macroParam(k)] == 0.0f);
            CHECK((!name.empty() && name.size() <= 9 && std::isupper(static_cast<unsigned char>(name.front())) != 0 &&
                   std::all_of(name.begin(), name.end(),
                               [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; })));
            const auto source = dt::macroSource(k);
            if (k == 0) {
                CHECK(signatures.insert(name).second);
                CHECK(std::count_if(preset->routes.begin(), preset->routes.end(),
                                    [source](const dt::ModRoute& r) { return r.active() && r.source == source; }) == 3);
            }
            CHECK(std::any_of(preset->routes.begin(), preset->routes.end(),
                              [source](const dt::ModRoute& r) { return r.active() && r.source == source; }));
        }
        // The velocity laws come first, then the macros' routes, leaving the player slots.
        CHECK(preset->routes[0].source == dt::ModSource::velocity);
        const auto used = std::count_if(preset->routes.begin(), preset->routes.end(),
                                        [](const dt::ModRoute& r) { return r.source != dt::ModSource::off; });
        CHECK(used <= dt::kModSlotCount - dt::kFreeSlotsInFactoryPresets);
        ++count;
    }
    CHECK(count == 100);
}
