// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/envelope.h"
#include "vl/params.h"
#include "vl/preset.h"
#include "vl/route_map.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <string>
#include <string_view>
#include <utility>

TEST_CASE("Valence parameter table is complete, unique, and round-trips normalization", "[core]") {
    std::set<std::string_view> keys;
    for (std::size_t i = 0; i < vl::kParamCount; ++i) {
        const auto& s = vl::kParams[i];
        CHECK(static_cast<std::size_t>(s.id) == i);
        CHECK(keys.insert(s.key).second);
        CHECK(vl::findParam(s.key) == s.id);
        CHECK(s.def >= s.min);
        CHECK(s.def <= s.max);

        const float n = vl::toNormalised(s, s.def);
        CHECK(n >= 0.0f);
        CHECK(n <= 1.0f);
        const float back = vl::fromNormalised(s, n);
        CHECK(back == Catch::Approx(s.def).margin(1.0e-3f * (s.max - s.min) + 1.0e-4f));
        CHECK_FALSE(vl::formatValue(s, s.def).empty());
    }
}

TEST_CASE("Live sees the macros first and no more than 64 automatable parameters", "[core]") {
    // Live opens an empty device panel when a plug-in has more than 64 automatable parameters; Push and the
    // panel show the first bank of eight first.
    std::size_t automatable = 0;
    for (const auto& s : vl::kParams)
        automatable += s.automatable ? 1u : 0u;
    CHECK(automatable <= vl::kMaxAutomatable);
    for (int k = 0; k < 8; ++k) {
        const auto& s = vl::kParams[static_cast<std::size_t>(k)];
        CHECK(s.key == "macro" + std::to_string(k + 1));
        CHECK(s.automatable);
    }
}

TEST_CASE("Valence preset JSON serializes and parses losslessly", "[core]") {
    vl::Preset p;
    p.name = "Test HyperLead";
    p.category = "Leads";
    p.params[vl::ParamId::cutoff1] = 4200.0f;
    p.params[vl::ParamId::hyperDensity] = 7.5f;
    p.params[vl::ParamId::satType] = static_cast<float>(vl::SatType::parabolicC1);
    p.params[vl::ParamId::vintageAir] = 1.0f;

    const std::string json = vl::serialisePreset(p);
    std::string err;
    const auto parsed = vl::parsePreset(json, &err);
    INFO("parse error: " << err);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == p.name);
    CHECK(parsed->category == p.category);
    CHECK(parsed->params[vl::ParamId::cutoff1] == Catch::Approx(4200.0f).margin(0.5f));
    CHECK(parsed->params[vl::ParamId::hyperDensity] == Catch::Approx(7.5f).margin(0.01f));
    CHECK(parsed->params.choice(vl::ParamId::satType) == static_cast<int>(vl::SatType::parabolicC1));
    CHECK(parsed->params.flag(vl::ParamId::vintageAir));
}

TEST_CASE("Valence curve shapes round-trip and skip what does not parse", "[core]") {
    hba::dsp::Curve curve{};
    hba::dsp::addPoint(curve, {0.0f, -1.0f, 0.3f, hba::dsp::Segment::line});
    hba::dsp::addPoint(curve, {0.4f, 0.8f, 0.0f, hba::dsp::Segment::hold});
    const std::vector<vl::CurveShape> shapes{{"Mine", curve}, {"Two", curve}};
    const auto back = vl::parseCurveShapes(vl::serialiseCurveShapes(shapes));
    REQUIRE(back.size() == 2);
    CHECK(back[0].name == "Mine");
    CHECK(back[1].curve == curve);

    CHECK(vl::parseCurveShapes("not json").empty());
    const auto partial = vl::parseCurveShapes(R"({"shapes": [{"name": "Bad", "points": 3},
        {"name": "Good", "points": [[0.0, 0.5, 0.0, "line"]]}]})");
    REQUIRE(partial.size() == 1);
    CHECK(partial[0].name == "Good");
}

TEST_CASE("Valence macro names and favourite lists round-trip", "[core]") {
    vl::Preset preset;
    preset.macroNames[0] = "Tone";
    preset.macroNames[7] = "Space";
    const auto back = vl::parsePreset(vl::serialisePreset(preset));
    REQUIRE(back.has_value());
    CHECK(back->macroNames[0] == "Tone");
    CHECK(back->macroNames[3].empty());
    CHECK(back->macroNames[7] == "Space");
    CHECK(vl::serialisePreset(vl::Preset{}).find("macroNames") == std::string::npos); // none set, none written

    const std::vector<std::string> names{"Asym Reese Monolith", "Comb Neuro Metallic"};
    CHECK(vl::parseNameList(vl::serialiseNameList(names)) == names);
    CHECK(vl::parseNameList("{}").empty());
}

TEST_CASE("Valence reads typed values the way it writes them", "[core]") {
    using vl::ParamId;
    const auto read = [](ParamId id, const char* text) { return vl::parseValueText(vl::spec(id), text); };
    CHECK(read(ParamId::cutoff1, "2.4k") == Catch::Approx(2400.0f));
    CHECK(read(ParamId::cutoff1, "800 Hz") == Catch::Approx(800.0f));
    CHECK(read(ParamId::ampDecay, "350 ms") == Catch::Approx(0.35f));
    CHECK(read(ParamId::ampDecay, "350") == Catch::Approx(0.35f)); // more than the range in seconds: ms
    CHECK(read(ParamId::ampDecay, "1.5") == Catch::Approx(1.5f));
    CHECK(read(ParamId::res1, "40%") == Catch::Approx(0.4f));
    CHECK(read(ParamId::res1, "40") == Catch::Approx(0.4f));
    CHECK(read(ParamId::filtEnvAmt, "-25") == Catch::Approx(-0.25f));
    CHECK(read(ParamId::outputGain, "-3 dB") == Catch::Approx(-3.0f));
    CHECK(read(ParamId::osc2Semi, "+7 st") == Catch::Approx(7.0f));
    CHECK(read(ParamId::oscBalance, "70:30") == Catch::Approx(-0.4f));
    CHECK(read(ParamId::oscBalance, "O1:65%") == Catch::Approx(-0.3f));
    CHECK(read(ParamId::oscBalance, "O2:65%") == Catch::Approx(0.3f));
    CHECK(read(ParamId::oscBalance, "50/50") == Catch::Approx(0.0f));
    // Whatever the instrument writes, it reads back.
    for (const auto id : {ParamId::oscBalance, ParamId::filterBalance, ParamId::cutoff1, ParamId::ampDecay,
                          ParamId::outputGain, ParamId::osc2Fine, ParamId::res1}) {
        const auto& s = vl::spec(id);
        for (float n : {0.0f, 0.2f, 0.5f, 0.8f, 1.0f}) {
            const float v = vl::fromNormalised(s, n);
            const auto back = vl::parseValueText(s, vl::formatValue(s, v));
            REQUIRE(back.has_value());
            CHECK(vl::toNormalised(s, *back) == Catch::Approx(n).margin(0.02));
        }
    }
    CHECK(read(ParamId::filterBalance, "F1 70") == Catch::Approx(-0.4f)); // Filter 1's share: 70% of the output
    CHECK(read(ParamId::cutoffLink, "on") == Catch::Approx(1.0f));
    CHECK(read(ParamId::filt1Type, "ladder 24") == Catch::Approx(2.0f));
    CHECK(read(ParamId::cutoff1, "99999") == Catch::Approx(20000.0f)); // clamped
    CHECK_FALSE(read(ParamId::cutoff1, "loud").has_value());
    CHECK_FALSE(read(ParamId::res1, "3 dB").has_value());
}

TEST_CASE("Valence routes keep their response maps in presets and sessions", "[core][matrix]") {
    using hba::dsp::Segment;
    vl::Preset preset;
    preset.modMatrix[0] = {vl::ModSource::lfo1, vl::ModDest::cutoff1, 0.5f};
    preset.modMatrix[1] = {vl::ModSource::macro2, vl::ModDest::drive, -0.4f};
    preset.modMatrix[1].map = hba::dsp::maps::make(
        {{0.5f, 0.0f, 0.0f, Segment::line}, {0.8f, 0.6f, -0.35f, Segment::smooth}, {1.0f, 1.0f, 0.0f, Segment::hold}});

    // Only the route with a map writes one, and it reads back as drawn.
    const std::string json = vl::serialisePreset(preset);
    std::size_t maps = 0;
    for (auto at = json.find("\"map\""); at != std::string::npos; at = json.find("\"map\"", at + 1))
        ++maps;
    CHECK(maps == 1);
    std::string err;
    const auto back = vl::parsePreset(json, &err);
    INFO("parse error: " << err);
    REQUIRE(back.has_value());
    CHECK(back->modMatrix == preset.modMatrix);
    CHECK(back->modMatrix[0].map.empty());

    // An entry without a map (every preset written before maps), or with an empty one, is straight.
    const auto old = vl::parsePreset(R"({"modMatrix": [
        {"source": "Macro 1", "dest": "Cutoff 1", "amount": 0.5},
        {"source": "LFO 1", "dest": "Drive", "amount": 0.3, "map": []}]})");
    REQUIRE(old.has_value());
    CHECK(old->modMatrix[0].source == vl::ModSource::macro1);
    CHECK(old->modMatrix[0].map.empty());
    CHECK(old->modMatrix[1].map.empty());
    // A map that is not one fails like a bad curve does.
    CHECK_FALSE(vl::parsePreset(R"({"modMatrix": [{"source": "LFO 1", "dest": "Drive", "amount": 0.3,
        "map": [[0.5, "up", 0.0, "line"]]}]})")
                    .has_value());

    // The session's copy: nothing while every map is straight, each slot's map when one is not.
    CHECK(vl::serialiseMatrixMaps(vl::ModMatrix{}).empty());
    vl::ModMatrix session = preset.modMatrix;
    session[15].map = hba::dsp::straightMap(true);
    vl::ModMatrix restored{};
    restored[0].map = hba::dsp::straightMap(false); // replaced, not merged
    vl::parseMatrixMaps(vl::serialiseMatrixMaps(session), restored);
    for (std::size_t i = 0; i < session.size(); ++i)
        CHECK(restored[i].map == session[i].map);
    // A session from before maps, or one that does not read, leaves every route straight.
    vl::parseMatrixMaps("", restored);
    CHECK(std::all_of(restored.begin(), restored.end(), [](const vl::ModSlot& s) { return s.map.empty(); }));
    restored[3].map = hba::dsp::straightMap(false);
    vl::parseMatrixMaps("not json", restored);
    CHECK(restored[3].map.empty());
}

TEST_CASE("The init patch plays the wheel and aftertouch through routes; a preset only through its own",
          "[core][matrix]") {
    // The moves the engine used to hard-wire, as ordinary routes: aftertouch +0.45 and +0.35 octave on the
    // cutoffs and +0.25 on the wave morph, the wheel +0.35 on LFO 1's depth.
    const auto init = vl::defaultModMatrix();
    const auto moves = [&](vl::ModSource source, vl::ModDest dest) {
        double total = 0.0;
        for (const auto& slot : init) {
            if (slot.source == source && slot.dest == dest)
                total += static_cast<double>(slot.amount) * vl::modDestInfo(dest).reach;
        }
        return total;
    };
    CHECK(moves(vl::ModSource::aftertouch, vl::ModDest::cutoff1) == Catch::Approx(0.45).margin(1.0e-6));
    CHECK(moves(vl::ModSource::aftertouch, vl::ModDest::cutoff2) == Catch::Approx(0.35).margin(1.0e-6));
    CHECK(moves(vl::ModSource::aftertouch, vl::ModDest::wtMorph) == Catch::Approx(0.25).margin(1.0e-6));
    CHECK(moves(vl::ModSource::modWheel, vl::ModDest::lfo1Amt) == Catch::Approx(0.35).margin(1.0e-6));
    // Twelve slots stay free for the player.
    CHECK(std::count_if(init.begin(), init.end(),
                        [](const vl::ModSlot& s) { return s.source == vl::ModSource::off; }) == vl::kModSlotCount - 4);

    // A preset's matrix is what its file lists: no routes when it lists none, the rest off when it lists some.
    const auto none = vl::parsePreset(R"({"name": "Bare"})");
    REQUIRE(none.has_value());
    CHECK(none->modMatrix == vl::ModMatrix{});
    const auto one = vl::parsePreset(R"({"modMatrix": [{"source": "Macro 1", "dest": "Drive", "amount": 0.5}]})");
    REQUIRE(one.has_value());
    CHECK(one->modMatrix[0].source == vl::ModSource::macro1);
    for (std::size_t i = 1; i < one->modMatrix.size(); ++i)
        CHECK(one->modMatrix[i].source == vl::ModSource::off);
    // The init patch keeps its routes through a save and a load.
    const auto saved = vl::parsePreset(vl::serialisePreset(vl::Preset{}));
    REQUIRE(saved.has_value());
    CHECK(saved->modMatrix == init);
}

TEST_CASE("The envelope and glide formulas put each stage's end at the time its control shows", "[core][time]") {
    using vl::EnvStage;
    CHECK(vl::kEnvAttackTimeConstants == Catch::Approx(std::log(vl::kEnvAttackAim / (vl::kEnvAttackAim - 1.0))));
    CHECK(vl::kEnvStageTimeConstants == Catch::Approx(std::log(1000.0)));
    CHECK(vl::kGlideSpan == Catch::Approx(1.0 - std::exp(-vl::kGlideCurve)));
    // From the shortest time each control offers (above the engine's floors, which only a route reaches).
    for (double time : {0.005, 0.05, 0.35, 2.0, 8.0}) {
        CAPTURE(time);
        // Attack: full at its time, not before.
        CHECK(vl::envelopeLevelAt(EnvStage::attack, time, time, 0.0) == Catch::Approx(1.0).margin(1.0e-12));
        CHECK(vl::envelopeLevelAt(EnvStage::attack, 0.999 * time, time, 0.0) < 1.0);
        CHECK(vl::envAttackSecondsFrom(0.0, time) == Catch::Approx(time).epsilon(1.0e-12));
        // From halfway up, it gets there sooner, on the same curve.
        const double halfway = vl::envAttackSecondsFrom(0.5, time);
        CHECK(halfway < time);
        CHECK(vl::envelopeLevelAt(EnvStage::attack, halfway, time, 0.5) == Catch::Approx(1.0).margin(1.0e-12));
        // Decay: 60 dB of the way from full to the sustain level at its time.
        for (double sustain : {0.0, 0.3, 0.72}) {
            const double gap = vl::envelopeLevelAt(EnvStage::decay, time, time, 1.0, sustain) - sustain;
            CHECK(gap == Catch::Approx((1.0 - sustain) * 1.0e-3).epsilon(1.0e-9));
        }
        // Release: 60 dB below where it started at its time.
        for (double from : {1.0, 0.72, 0.1}) {
            CHECK(20.0 * std::log10(vl::envelopeLevelAt(EnvStage::release, time, time, from) / from) ==
                  Catch::Approx(-60.0).margin(1.0e-9));
        }
        // Glide: on its way, then there at its time.
        CHECK(vl::glideProgressAt(0.0, time) == 0.0);
        CHECK(vl::glideProgressAt(0.5 * time, time) > 0.5);
        CHECK(vl::glideProgressAt(0.999 * time, time) < 1.0);
        CHECK(vl::glideProgressAt(time, time) == 1.0);
        CHECK(vl::glideProgressAt(time * (1.0 - 1.0e-9), time) == Catch::Approx(1.0).margin(1.0e-8));
    }
    CHECK(vl::glideProgressAt(0.01, 0.0) == 1.0); // no glide: there at once
    // A held note: up, down to the sustain, then released from the sustain.
    const double a = 0.01, d = 0.2, s = 0.5, r = 0.3, gate = 1.0;
    CHECK(vl::adsrLevelAt(a, a, d, s, r, gate) == Catch::Approx(1.0));
    CHECK(vl::adsrLevelAt(a + d, a, d, s, r, gate) == Catch::Approx(s + (1.0 - s) * 1.0e-3));
    CHECK(vl::adsrLevelAt(gate + r, a, d, s, r, gate) ==
          Catch::Approx(vl::adsrLevelAt(gate, a, d, s, r, gate) * 1.0e-3));
    // Released during the attack: the release starts from wherever the attack had got to.
    const double early = vl::adsrLevelAt(0.5 * a, a, d, s, r, 0.5 * a);
    CHECK(early < 1.0);
    CHECK(vl::adsrLevelAt(0.5 * a + r, a, d, s, r, 0.5 * a) == Catch::Approx(early * 1.0e-3));
}

TEST_CASE("Filter Balance is a crossfade wherever it applies", "[core]") {
    CHECK(vl::filterBalanceApplies(vl::FilterRouting::serial4));
    CHECK_FALSE(vl::filterBalanceApplies(vl::FilterRouting::serial6));
    CHECK(vl::filterBalanceApplies(vl::FilterRouting::parallel));
    CHECK(vl::filterBalanceApplies(vl::FilterRouting::split));
    CHECK(vl::filterBalanceShare(-1.0) == 0.0);
    CHECK(vl::filterBalanceShare(0.0) == 0.5);
    CHECK(vl::filterBalanceShare(1.0) == 1.0);
    CHECK(vl::filterBalanceShare(-0.5) == Catch::Approx(0.25));
    CHECK(vl::filterBalanceShare(-3.0) == 0.0);
    CHECK(vl::filterBalanceShare(3.0) == 1.0);
    // The control's text says the same: each filter's share of the output, Centre where the shares are even.
    const auto& balance = vl::spec(vl::ParamId::filterBalance);
    CHECK(vl::formatValue(balance, 0.0f) == "Center");
    CHECK(vl::formatValue(balance, 0.005f) == "Center");
    CHECK(vl::formatValue(balance, 0.02f) == "F2 51%");
    CHECK(vl::formatValue(balance, -0.5f) == "F1 75%");
    CHECK(vl::formatValue(balance, 1.0f) == "F2 100%");
    for (int i = -100; i <= 100; ++i) {
        const float v = static_cast<float>(i) / 100.0f;
        const auto text = vl::formatValue(balance, v);
        CAPTURE(v, text);
        const auto back = vl::parseValueText(balance, text);
        REQUIRE(back.has_value());
        CHECK(vl::formatValue(balance, *back) == text);
        CHECK(std::abs(*back - v) <= 0.0101f); // half a percent of share is a hundredth of the travel
    }
}

TEST_CASE("A route's map plays exactly what the editor draws", "[core][matrix][maps]") {
    using hba::dsp::Segment;
    using hba::dsp::maps::make;
    struct Case {
        const char* name;
        hba::dsp::MapCurve map;
    };
    hba::dsp::MapCurve staircase;
    for (int i = 0; i < 16; ++i)
        hba::dsp::addMapPoint(staircase, {static_cast<float>(i) / 16.0f, i % 2 ? 1.0f : -1.0f, 0.0f, Segment::hold});
    hba::dsp::MapCurve zigzag;
    for (int i = 0; i < 16; ++i) {
        const float x = 0.03f + 0.06f * static_cast<float>(i) + 0.004f * static_cast<float>(i % 3);
        hba::dsp::addMapPoint(zigzag, {x, i % 2 ? 1.0f : -1.0f, (i % 5 - 2) * 0.5f, Segment::line});
    }
    const std::array<Case, 9> cases{{
        {"straight", make({{0.0f, -1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}})},
        {"tension +1", make({{0.0f, -1.0f, 1.0f}, {1.0f, 1.0f, 0.0f}})},
        {"tension -1", make({{0.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 0.0f}})},
        {"tension +1 on 2%", make({{0.49f, -1.0f, 1.0f}, {0.51f, 1.0f, 0.0f}})},
        {"hold step at 0.3", make({{0.0f, -1.0f, 0.0f, Segment::hold}, {0.3f, 1.0f, 0.0f}})},
        {"hold step on a step edge", make({{0.0f, -1.0f, 0.0f, Segment::hold}, {0.25f, 1.0f, 0.0f}})},
        {"smooth 3%", make({{0.5f, -1.0f, 0.0f, Segment::smooth}, {0.53f, 1.0f, 0.0f}})},
        {"16-step staircase", staircase},
        {"16-point zigzag", zigzag},
    }};
    for (const auto& c : cases) {
        for (bool bipolar : {false, true}) {
            CAPTURE(c.name, bipolar);
            vl::RouteMap route;
            route.build(c.map, bipolar);
            const auto source = [bipolar](double x01) { return bipolar ? 2.0 * x01 - 1.0 : x01; };
            // At each breakpoint and just either side of it (well inside one of the table's 256 steps): exact.
            for (int p = 0; p < c.map.count; ++p) {
                const double x = static_cast<double>(c.map.points[static_cast<std::size_t>(p)].x);
                for (double dx : {-1.0e-3, -1.0e-5, 0.0, 1.0e-5, 1.0e-3}) {
                    const double src = source(std::clamp(x + dx, 0.0, 1.0));
                    CHECK(route(src) == hba::dsp::mapSource(c.map, src, bipolar));
                }
            }
            // Everywhere else within kTolerance's neighbourhood of the drawn map.
            double worst = 0.0;
            constexpr int kProbes = 200000;
            for (int i = 0; i <= kProbes; ++i) {
                const double src = source(static_cast<double>(i) / kProbes);
                worst = std::max(worst, std::abs(route(src) - hba::dsp::mapSource(c.map, src, bipolar)));
            }
            CHECK(worst < 1.0e-3);
        }
    }
    // An empty map is the source itself.
    vl::RouteMap straight;
    straight.build({}, true);
    CHECK(straight(-0.37) == -0.37);
    CHECK(straight.exactSteps() == 0);
}

TEST_CASE("Rates read back as written: two figures below 1 Hz", "[core][text]") {
    using vl::ParamId;
    const auto& rate = vl::spec(ParamId::lfo1Rate);
    CHECK(vl::formatValue(rate, 0.05f) == "0.050 Hz");
    CHECK(vl::formatValue(rate, 0.85f) == "0.85 Hz");
    CHECK(vl::formatValue(rate, 2.4f) == "2.4 Hz");
    CHECK(vl::formatValue(vl::spec(ParamId::cutoff1), 99.97f) == "100 Hz"); // the form of the value it shows
    CHECK(vl::formatValue(vl::spec(ParamId::ampDecay), 0.9996f) == "1.00 s");

    // Every Hz and seconds control: the text reads back within half of its last digit, and the value read
    // back writes the same text.
    const auto lastDigit = [](const std::string& text) {
        const auto dot = text.find('.');
        int decimals = 0;
        for (auto i = dot == std::string::npos ? text.size() : dot + 1;
             i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0; ++i)
            ++decimals;
        const double scale = text.find("k Hz") != std::string::npos  ? 1000.0
                             : text.find(" ms") != std::string::npos ? 0.001
                                                                     : 1.0;
        return std::pow(10.0, -decimals) * scale;
    };
    for (const auto& s : vl::kParams) {
        if (s.kind != vl::ParamKind::continuous || (s.unit != "Hz" && s.unit != "s"))
            continue;
        CAPTURE(s.key);
        for (int i = 0; i <= 400; ++i) {
            const float v = vl::fromNormalised(s, static_cast<float>(i) / 400.0f);
            const auto text = vl::formatValue(s, v);
            CAPTURE(v, text);
            const auto back = vl::parseValueText(s, text);
            REQUIRE(back.has_value());
            CHECK(vl::formatValue(s, *back) == text);
            if (text != "Off")
                CHECK(std::abs(static_cast<double>(*back - v)) <= 0.5 * lastDigit(text) * 1.0001 + 1.0e-6);
            // Below 1 Hz a rate keeps two significant figures (of the value it shows).
            if (s.unit == "Hz" && v < 0.995f)
                CHECK(lastDigit(text) <= 0.1 * static_cast<double>(*back) + 1.0e-6);
        }
    }

    // An LFO's rate is always its free rate, in Hz: its note value is its Length.
    CHECK(vl::formatValue(rate, 0.05f) == "0.050 Hz");
    CHECK_FALSE(vl::parseValueText(rate, "1/8T").has_value());
}

TEST_CASE("Valence keeps eleven banks of eight, the macros first, and at most 64 automatable", "[core][lfo]") {
    CHECK(vl::kParamCount == 88);
    std::size_t automatable = 0;
    for (const auto& s : vl::kParams)
        automatable += s.automatable ? 1u : 0u;
    CHECK(automatable == 64);
    // Of an LFO's twelve controls, only its rate, speed and depth are automatable; each LFO lists them in
    // LfoField's order.
    for (int lane = 0; lane < vl::kLfoLaneCount; ++lane) {
        for (int f = 0; f < vl::kLfoFieldCount; ++f) {
            const auto field = static_cast<vl::LfoField>(f);
            const auto& s = vl::spec(vl::lfoParam(lane, field));
            CAPTURE(lane, s.key);
            CHECK(s.automatable ==
                  (field == vl::LfoField::rate || field == vl::LfoField::speed || field == vl::LfoField::depth));
        }
    }
    constexpr std::array<std::string_view, 12> kKeys{"Shape", "Mode",  "Length",  "Feel", "Rate", "Speed",
                                                     "Phase", "Swing", "Sustain", "Loop", "Dest", "Amt"};
    for (int lane = 0; lane < vl::kLfoLaneCount; ++lane) {
        for (int f = 0; f < vl::kLfoFieldCount; ++f) {
            const auto& s = vl::spec(vl::lfoParam(lane, static_cast<vl::LfoField>(f)));
            CHECK(s.key == "lfo" + std::to_string(lane + 1) + std::string(kKeys[static_cast<std::size_t>(f)]));
        }
    }
}

TEST_CASE("The LFOs' choices are the studio's lane shapes, modes, lengths and feels", "[core][lfo]") {
    using vl::ParamId;
    const auto& shape = vl::spec(ParamId::lfo1Shape);
    REQUIRE(shape.choices.size() == 9);
    CHECK(shape.choices[static_cast<std::size_t>(vl::LfoShape::rampUp)] == "Ramp up");
    CHECK(shape.choices[static_cast<std::size_t>(vl::LfoShape::steps)] == "Steps");
    CHECK(shape.choices[static_cast<std::size_t>(vl::LfoShape::adsr)] == "ADSR");
    const auto& mode = vl::spec(ParamId::lfo2Mode);
    REQUIRE(mode.choices.size() == 5);
    CHECK(mode.choices[static_cast<std::size_t>(vl::LfoMode::oneShot)] == "Envelope");
    CHECK(mode.choices[static_cast<std::size_t>(vl::LfoMode::freeRetrig)] == "Free R");
    CHECK(vl::spec(ParamId::lfo1Length).choices.size() == hba::dsp::kLaneLengthLabels.size());
    CHECK(vl::spec(ParamId::lfo1Feel).choices.size() == hba::dsp::kLaneFeelLabels.size());

    // The defaults: LFO 1 a free sine at 0.85 Hz on Cutoff 1, LFO 2 a free triangle at 2.4 Hz starting at its
    // trough (270 degrees into the lane triangle), both a quarter note long, straight, at x1, unswung.
    const vl::Params p;
    for (int lane = 0; lane < 2; ++lane) {
        const auto t = vl::lfoTime(p, lane);
        CHECK(t.mode == vl::LfoMode::freeRun);
        CHECK(t.gridQuarters == 1.0);
        CHECK(t.quarters == 1.0);
        CHECK(t.speed == 1.0);
        CHECK(t.feel == 0);
        CHECK(t.swing == 0.5);
        CHECK(t.sustain == 1.0);
        CHECK_FALSE(t.loop);
    }
    CHECK(p.choice(ParamId::lfo1Shape) == static_cast<int>(vl::LfoShape::sine));
    CHECK(p.choice(ParamId::lfo2Shape) == static_cast<int>(vl::LfoShape::triangle));
    CHECK(vl::lfoTime(p, 0).hz == Catch::Approx(0.85));
    CHECK(vl::lfoTime(p, 1).hz == Catch::Approx(2.4));
    CHECK(vl::lfoTime(p, 0).phaseDeg == 0.0);
    CHECK(vl::lfoTime(p, 1).phaseDeg == 270.0);
    CHECK(hba::dsp::laneWaveform(hba::dsp::LaneWaveform::triangle, 0.75, 1) == -1.0);
}

TEST_CASE("An LFO's time: the length stretched by the feel and read at the speed's step", "[core][lfo]") {
    using vl::ParamId;
    vl::Params p;
    for (std::size_t len = 0; len < hba::dsp::kLaneLengthQuarters.size(); ++len) {
        for (int feel = 0; feel < 3; ++feel) {
            for (const float speed : {0.25f, 0.4f, 1.0f, 1.22f, 1.23f, 1.3f, 3.0f, 4.0f}) {
                p[ParamId::lfo2Length] = static_cast<float>(len);
                p[ParamId::lfo2Feel] = static_cast<float>(feel);
                p[ParamId::lfo2Speed] = speed;
                const auto t = vl::lfoTime(p, 1);
                CAPTURE(len, feel, speed);
                const double step = hba::dsp::laneSpeedStep(static_cast<double>(speed));
                CHECK(t.speed == step);
                CHECK(t.gridQuarters == hba::dsp::kLaneLengthQuarters[len]);
                CHECK(t.quarters == hba::dsp::kLaneLengthQuarters[len] *
                                        hba::dsp::kLaneFeelFactors[static_cast<std::size_t>(feel)] / step);
                CHECK(t.hz == Catch::Approx(2.4 * step));
            }
        }
    }
    // Between steps it plays the nearer by ratio; a triplet is exactly two thirds.
    p[ParamId::lfo2Speed] = 1.22f;
    CHECK(vl::lfoTime(p, 1).speed == 1.0);
    p[ParamId::lfo2Speed] = 1.23f;
    CHECK(vl::lfoTime(p, 1).speed == 1.5);
    p[ParamId::lfo2Speed] = 1.0f;
    p[ParamId::lfo2Length] = 7.0f; // 1/4
    p[ParamId::lfo2Feel] = 2.0f;   // triplet
    CHECK(vl::lfoTime(p, 1).quarters == 2.0 / 3.0);

    // What the matrix adds: rate and speed in octaves, phase in degrees, swing in its own units, clamped.
    vl::LfoTimeMods mods;
    mods.rateOctaves = 1.0;
    mods.speedOctaves = 1.0;
    mods.phaseDeg = 45.0;
    mods.swing = 0.5;
    p[ParamId::lfo2Phase] = 90.0f;
    p[ParamId::lfo2Swing] = 0.6f;
    const auto moved = vl::lfoTime(p, 1, mods);
    CHECK(moved.speed == 2.0);
    CHECK(moved.hz == Catch::Approx(2.4 * 2.0 * 2.0));
    CHECK(moved.quarters == (2.0 / 3.0) / 2.0);
    CHECK(moved.phaseDeg == Catch::Approx(135.0));
    CHECK(moved.swing == Catch::Approx(0.75));
    mods.rateOctaves = 8.0; // the fastest a route takes the free rate, before the speed
    CHECK(vl::lfoTime(p, 1, mods).hz == Catch::Approx(vl::kLfoMaxModHz * 2.0));
    // Envelope reads its phase as where it starts: a route past 360 comes round.
    p[ParamId::lfo2Mode] = static_cast<float>(vl::LfoMode::oneShot);
    mods.phaseDeg = 300.0;
    CHECK(vl::lfoTime(p, 1, mods).phaseDeg == Catch::Approx(30.0));
    // With nothing moved, the overload with no moves is the same time.
    const auto set = vl::lfoTime(p, 1);
    const auto none = vl::lfoTime(p, 1, vl::LfoTimeMods{});
    CHECK(set.quarters == none.quarters);
    CHECK(set.hz == none.hz);
    CHECK(set.phaseDeg == none.phaseDeg);
}

TEST_CASE("LFO speed, swing and phase read back as written", "[core][lfo][text]") {
    using vl::ParamId;
    const auto& speed = vl::spec(ParamId::lfo1Speed);
    // Speed shows the step it plays; every step's label reads back to that step.
    for (std::size_t i = 0; i < hba::dsp::kLaneSpeeds.size(); ++i) {
        const auto label = std::string(hba::dsp::kLaneSpeedLabels[i]);
        CAPTURE(label);
        CHECK(vl::formatValue(speed, static_cast<float>(hba::dsp::kLaneSpeeds[i])) == label);
        const auto back = vl::parseValueText(speed, label);
        REQUIRE(back.has_value());
        CHECK(static_cast<double>(*back) == Catch::Approx(hba::dsp::kLaneSpeeds[i]).epsilon(1.0e-6));
        CHECK(vl::formatValue(speed, *back) == label);
    }
    CHECK(vl::formatValue(speed, 2.0f) == "\u00d72");
    CHECK(vl::parseValueText(speed, "\u00d72") == Catch::Approx(2.0f));
    CHECK(vl::parseValueText(speed, "x2") == Catch::Approx(2.0f));
    CHECK(vl::parseValueText(speed, "1/2") == Catch::Approx(0.5f));
    CHECK(vl::parseValueText(speed, "\u00f71.5") == Catch::Approx(2.0f / 3.0f));
    CHECK(vl::parseValueText(speed, "double") == Catch::Approx(2.0f));
    CHECK(vl::formatValue(speed, 1.3f) == "\u00d71.5"); // between steps: the one it plays
    CHECK(vl::formatValue(speed, 1.2f) == "\u00d71");
    CHECK_FALSE(vl::parseValueText(speed, "fast").has_value());
    // Through the normalised range and back (the host's path).
    for (int i = 0; i <= 100; ++i) {
        const float v = vl::fromNormalised(speed, static_cast<float>(i) / 100.0f);
        const auto text = vl::formatValue(speed, v);
        const auto back = vl::parseValueText(speed, text);
        REQUIRE(back.has_value());
        CHECK(vl::formatValue(speed, *back) == text);
    }

    const auto& swing = vl::spec(ParamId::lfo2Swing);
    CHECK(vl::formatValue(swing, 0.5f) == "50%");
    CHECK(vl::formatValue(swing, 0.75f) == "75%");
    for (int percent = 50; percent <= 75; ++percent) {
        const auto text = std::to_string(percent) + "%";
        const auto back = vl::parseValueText(swing, text);
        REQUIRE(back.has_value());
        CHECK(static_cast<double>(*back) == Catch::Approx(percent / 100.0));
        CHECK(vl::formatValue(swing, *back) == text);
    }
    CHECK(vl::parseValueText(swing, "90%") == Catch::Approx(0.75f)); // clamped

    const auto& phase = vl::spec(ParamId::lfo1Phase);
    CHECK(vl::formatValue(phase, 270.0f) == "270\u00b0");
    for (const char* text : {"0\u00b0", "90\u00b0", "270\u00b0", "360\u00b0"}) {
        const auto back = vl::parseValueText(phase, text);
        REQUIRE(back.has_value());
        CHECK(vl::formatValue(phase, *back) == text);
    }
    CHECK(vl::parseValueText(phase, "90 deg") == Catch::Approx(90.0f));
    CHECK(vl::parseValueText(phase, "45") == Catch::Approx(45.0f));
    CHECK_FALSE(vl::parseValueText(phase, "45 Hz").has_value());

    const auto& sustain = vl::spec(ParamId::lfo1Sustain);
    CHECK(vl::formatValue(sustain, 0.4f) == "40%");
    CHECK(vl::parseValueText(sustain, "40%") == Catch::Approx(0.4f));
    CHECK(vl::parseValueText(vl::spec(ParamId::lfo1Loop), "on") == Catch::Approx(1.0f));
    CHECK(vl::parseValueText(vl::spec(ParamId::lfo1Length), "1/16") == Catch::Approx(9.0f));
    CHECK(vl::parseValueText(vl::spec(ParamId::lfo1Feel), "dotted") == Catch::Approx(1.0f));
    CHECK(vl::parseValueText(vl::spec(ParamId::lfo1Mode), "free r") == Catch::Approx(4.0f));
    CHECK(vl::parseValueText(vl::spec(ParamId::lfo1Shape), "ramp down") == Catch::Approx(3.0f));
}

TEST_CASE("A preset keeps every LFO control", "[core][lfo]") {
    using vl::ParamId;
    vl::Preset p;
    p.params[ParamId::lfo1Shape] = static_cast<float>(vl::LfoShape::drift);
    p.params[ParamId::lfo1Mode] = static_cast<float>(vl::LfoMode::oneShot);
    p.params[ParamId::lfo1Length] = 3.0f;
    p.params[ParamId::lfo1Feel] = 1.0f;
    p.params[ParamId::lfo1Rate] = 3.3f;
    p.params[ParamId::lfo1Speed] = 1.5f;
    p.params[ParamId::lfo1Phase] = 135.0f;
    p.params[ParamId::lfo1Swing] = 0.62f;
    p.params[ParamId::lfo1Sustain] = 0.35f;
    p.params[ParamId::lfo1Loop] = 1.0f;
    p.params[ParamId::lfo2Shape] = static_cast<float>(vl::LfoShape::steps);
    p.params[ParamId::lfo2Mode] = static_cast<float>(vl::LfoMode::retrig);
    p.params[ParamId::lfo2Length] = 9.0f;
    p.params[ParamId::lfo2Feel] = 2.0f;
    p.params[ParamId::lfo2Speed] = 0.5f;
    p.params[ParamId::lfo2Phase] = 0.0f;
    p.params[ParamId::lfo2Swing] = 0.75f;
    p.params[ParamId::lfo2Sustain] = 0.0f;

    const std::string json = vl::serialisePreset(p);
    CHECK(json.find("\"lfo1Shape\": \"Drift\"") != std::string::npos);
    CHECK(json.find("\"lfo1Mode\": \"Envelope\"") != std::string::npos);
    CHECK(json.find("\"lfo1Length\": \"4 bars\"") != std::string::npos);
    CHECK(json.find("\"lfo2Feel\": \"Triplet\"") != std::string::npos);
    CHECK(json.find("\"lfo1Loop\": true") != std::string::npos);
    std::string err;
    const auto back = vl::parsePreset(json, &err);
    INFO(err);
    REQUIRE(back.has_value());
    for (int lane = 0; lane < vl::kLfoLaneCount; ++lane) {
        for (int f = 0; f < vl::kLfoFieldCount; ++f) {
            const ParamId id = vl::lfoParam(lane, static_cast<vl::LfoField>(f));
            CAPTURE(vl::spec(id).key);
            CHECK(back->params[id] == Catch::Approx(p.params[id]).margin(1.0e-6));
        }
    }
}

TEST_CASE("The matrix reaches the LFOs' speed, phase and swing", "[core][lfo][matrix]") {
    using vl::ModDest;
    CHECK(static_cast<int>(ModDest::count) == 51);
    const std::array<std::pair<ModDest, std::string_view>, 6> added{{{ModDest::lfo1Speed, "LFO1 Speed"},
                                                                     {ModDest::lfo1Phase, "LFO1 Phase"},
                                                                     {ModDest::lfo1Swing, "LFO1 Swing"},
                                                                     {ModDest::lfo2Speed, "LFO2 Speed"},
                                                                     {ModDest::lfo2Phase, "LFO2 Phase"},
                                                                     {ModDest::lfo2Swing, "LFO2 Swing"}}};
    for (const auto& [dest, name] : added) {
        CAPTURE(name);
        CHECK(vl::modDestName(dest) == name);
        CHECK(vl::findModDest(name) == dest);
        CHECK_FALSE(vl::modDestInfo(dest).perVoice);
    }
    CHECK(vl::modDestInfo(ModDest::lfo1Speed).param == vl::ParamId::lfo1Speed);
    CHECK(vl::modDestInfo(ModDest::lfo2Speed).reach == 2.0);
    CHECK(vl::modDestInfo(ModDest::lfo1Phase).reach == 180.0);
    CHECK(vl::modDestInfo(ModDest::lfo2Swing).reach == 0.125);
    CHECK(vl::modDestFor(vl::ParamId::lfo2Swing) == ModDest::lfo2Swing);
    // The rates keep their meaning: the free rate, in octaves.
    CHECK(vl::modDestInfo(ModDest::lfo1Rate).param == vl::ParamId::lfo1Rate);
    CHECK(vl::modDestInfo(ModDest::lfo1Rate).reach == 3.0);
}
