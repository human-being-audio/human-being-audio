// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/modulation.h"
#include "kd/param_help.h"
#include "kd/params.h"

#include <hba/core/param_help.h>
#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <limits>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace kd;
using Catch::Matchers::WithinAbs;

TEST_CASE("The 64 featured parameters are the macros, each pad's live six, the output and the swing", "[params]") {
    std::vector<std::string> expected;
    for (int k = 1; k <= kMacroCount; ++k)
        expected.push_back("macro" + std::to_string(k));
    for (int p = 1; p <= kPadCount; ++p)
        for (const char* field : {"Level", "Tune", "Speed", "Start", "End", "Loop"})
            expected.push_back("pad" + std::to_string(p) + field);
    expected.push_back("level");
    expected.push_back("swing");
    std::vector<std::string> featured;
    for (const auto& s : kParams)
        if (s.featured)
            featured.push_back(std::string(s.key));
    INFO("The host's 64 are fixed by the contract: reach anything else through a macro route");
    CHECK(featured == expected);
}

TEST_CASE("Every pad and Motion field names its own parameter", "[params]") {
    for (int p = 0; p < kPadCount; ++p) {
        CHECK(spec(padParam(p, PadField::level)).name ==
              std::string(kPadNames[static_cast<std::size_t>(p)]) + " level");
        CHECK(padOf(padParam(p, PadField::bus)) == p);
        CHECK(padFieldOf(padParam(p, PadField::release)) == PadField::release);
    }
    CHECK(padOf(ParamId::level) == -1);
    CHECK(padOf(ParamId::tune) == -1);
    CHECK(padOf(ParamId::mod1On) == -1);
    CHECK(spec(modParam(2, ModField::speed)).key == "mod3Speed");
    CHECK(findParam("pad9Choke") == padParam(8, PadField::choke));
    CHECK_FALSE(findParam("pad10Level").has_value());
    INFO("A new kit chokes the closed hat against the open one and sends the hats to Air");
    const Params p;
    CHECK(p.choice(ParamId::pad4Choke) == 1);
    CHECK(p.choice(ParamId::pad5Choke) == 1);
    CHECK(p.choice(ParamId::pad1Choke) == 0);
    CHECK(p.choice(ParamId::pad5Bus) == static_cast<int>(Bus::air));
    CHECK(p.choice(ParamId::pad1Bus) == static_cast<int>(Bus::body));
    CHECK(padMode(p, 0) == PadMode::oneShot);
    CHECK(padEngine(p, 0) == PadEngine::classic);
}

TEST_CASE("Every pad has a stereo output routing parameter defaulting to Main", "[params][multiout]") {
    REQUIRE(kOutputCount == 1 + kPadCount);
    CHECK(choices::output[0] == "Main");
    const Params defaults;
    for (int p = 0; p < kPadCount; ++p) {
        const auto id = padParam(p, PadField::output);
        const auto& s = spec(id);
        const std::string expectedKey = "pad" + std::to_string(p + 1) + "Output";
        INFO(expectedKey);
        CHECK(s.key == expectedKey);
        CHECK(findParam(expectedKey) == id);
        CHECK(padOf(id) == p);
        CHECK(padFieldOf(id) == PadField::output);
        CHECK(s.kind == ParamKind::choice);
        CHECK(s.choices.size() == static_cast<std::size_t>(kOutputCount));
        CHECK(s.choices[0] == "Main");
        CHECK(s.choices[static_cast<std::size_t>(p + 1)] == kPadNames[static_cast<std::size_t>(p)]);
        CHECK(s.def == 0.0f);
        CHECK(defaults.choice(id) == 0);
        CHECK_FALSE(s.featured);
        CHECK(s.automatable);
        CHECK_FALSE(modDestFor(id).has_value());
        CHECK(formatValue(s, static_cast<float>(p + 1)) == kPadNames[static_cast<std::size_t>(p)]);
        CHECK(parseValueText(s, kPadNames[static_cast<std::size_t>(p)]) == static_cast<float>(p + 1));
    }
}

TEST_CASE("Every pad has the sample engines' rows, as the shared rows give them", "[params][engines]") {
    using hba::core::SampleField;
    for (int p = 0; p < kPadCount; ++p) {
        int destinations = 0;
        for (std::size_t f = 0; f < hba::core::kSampleFieldCount; ++f) {
            const auto field = static_cast<SampleField>(f);
            const auto& row = hba::core::sampleRange(field);
            const auto id = padParam(p, padField(field));
            const auto& s = spec(id);
            INFO(s.key);
            CHECK(padOf(id) == p);
            CHECK(padFieldOf(id) == padField(field));
            CHECK(s.key == "pad" + std::to_string(p + 1) + std::string(hba::core::kSampleKeySuffixes[f]));
            CHECK(s.name.starts_with(std::string(kPadNames[static_cast<std::size_t>(p)]) + " "));
            CHECK(s.min == row.min);
            CHECK(s.max == row.max);
            CHECK(s.def == row.def);
            CHECK(s.skew == row.skew);
            CHECK(s.unit == row.unit);
            CHECK(s.whole == row.whole);
            CHECK(s.choices.data() == row.choices.data());
            CHECK(s.section == Section::engine);
            CHECK_FALSE(s.featured);
            CHECK(s.automatable);
            destinations += modDestFor(id).has_value() ? 1 : 0;
        }
        CHECK(destinations == 19);
    }
    CHECK(spec(ParamId::pad1Taper).name == "Kick taper");
    CHECK(spec(ParamId::pad4OddEven).name == "Closed hat odd/even");
    CHECK(spec(ParamId::pad9Formant).key == "pad9Formant");
    INFO("Nine pads of them take the matrix past a byte's destinations");
    CHECK(kModDestCount > 256);
    STATIC_CHECK(sizeof(ModDest) == 2);
}

TEST_CASE("Each engine reads only its own rows, and Classic none of them", "[params][engines]") {
    CHECK(engineReads(PadEngine::granular, PadField::size));
    CHECK(engineReads(PadEngine::granular, PadField::taper));
    CHECK_FALSE(engineReads(PadEngine::granular, PadField::sift));
    CHECK(engineReads(PadEngine::spectral, PadField::low));
    CHECK(engineReads(PadEngine::additive, PadField::partials));
    CHECK(engineReads(PadEngine::spectral, PadField::formant));
    CHECK(engineReads(PadEngine::additive, PadField::formant));
    CHECK_FALSE(engineReads(PadEngine::granular, PadField::formant));
    for (int f = 0; f < kPadFieldCount; ++f) {
        const auto field = static_cast<PadField>(f);
        CHECK(engineReads(PadEngine::classic, field) == !isSampleField(field));
    }
}

TEST_CASE("Partials plays and reads in whole numbers; Taper names its windows", "[params][engines]") {
    const auto& partials = spec(ParamId::pad1Partials);
    CHECK(formatValue(partials, 64.0f) == "64");
    CHECK(formatValue(partials, 63.6f) == "64");
    Params p;
    p.set(ParamId::pad1Partials, 12.4f);
    CHECK(p[ParamId::pad1Partials] == 12.0f);
    CHECK(parseValueText(partials, "200") == 200.0f);
    CHECK(partials.max == static_cast<float>(hba::core::kPartialLimit));
    const auto& taper = spec(ParamId::pad2Taper);
    CHECK(formatValue(taper, 2.0f) == "Pluck");
    CHECK(parseValueText(taper, "swell") == 3.0f);
    CHECK(formatValue(spec(ParamId::pad1Low), 20.0f) == "20.0 Hz");
}

TEST_CASE("Every continuous parameter but the macros and the tempo is a destination, read live",
          "[params][modulation]") {
    for (const auto& s : kParams) {
        const bool dest = modDestFor(s.id).has_value();
        INFO(s.key);
        if (s.kind != ParamKind::continuous || s.section == Section::macro || s.id == ParamId::tempo)
            CHECK_FALSE(dest);
        else
            CHECK(dest);
    }
    INFO("Start too: Classic takes it at the hit itself, the other engines scrub with it");
    for (const auto& info : Matrix::kDests)
        CHECK(info.timing == ModTiming::block);
    CHECK(modDestFor(modParam(0, ModField::speed)).has_value());
    CHECK(modDestFor(modParam(3, ModField::depth)).has_value());
    CHECK_FALSE(modDestFor(modParam(0, ModField::rate)).has_value());
}

TEST_CASE("An empty response map moves a destination exactly as no map does", "[modulation]") {
    // One route to each of two destinations, so each sum is one send: the source times the amount, bit for bit, read
    // through the matrix or through the table an engine bakes for every-sample reads.
    ModRoutes routes{};
    routes[0] = Matrix::route(ModSource::mod1, ParamId::pad3Tune, 0.37f);
    routes[1] = Matrix::route(ModSource::rnd, ParamId::pad3End, -0.21f, hba::dsp::MapCurve{});
    hba::dsp::MapTable table;
    table.build(hba::dsp::MapCurve{}, true);
    ModSourceValues values{};
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    for (int i = 0; i < 1000; ++i) {
        const double a = u(rng), b = u(rng);
        values[static_cast<std::size_t>(ModSource::mod1)] = a;
        values[static_cast<std::size_t>(ModSource::rnd)] = b;
        const auto sums = Matrix::sums(routes, values);
        CHECK(sums[static_cast<std::size_t>(*modDestFor(ParamId::pad3Tune))] == a * static_cast<double>(0.37f));
        CHECK(sums[static_cast<std::size_t>(*modDestFor(ParamId::pad3End))] == b * static_cast<double>(-0.21f));
        CHECK(hba::core::routeSendTable(routes[1], table, b) == b * static_cast<double>(-0.21f));
    }
}

TEST_CASE("A new kit's macros each move something and are named for it", "[modulation]") {
    const auto routes = defaultRoutes();
    const auto names = defaultMacroNames();
    std::set<std::string> unique(names.begin(), names.end());
    CHECK(unique.size() == static_cast<std::size_t>(kMacroCount));
    for (int k = 0; k < kMacroCount; ++k) {
        int used = 0;
        for (const auto& r : routes)
            used += r.source == macroSource(k) && r.amount != 0.0f ? 1 : 0;
        INFO(names[static_cast<std::size_t>(k)]);
        CHECK(used > 0);
    }
    INFO("At rest (every macro at 0) a new kit plays as set");
    const Params set;
    const auto played = Matrix::apply(set, Matrix::sums(routes, restingSources(set)));
    CHECK(played.values == set.values);
}

TEST_CASE("Every parameter's text reads back as itself through a host's float round trip", "[params]") {
    const std::span<const ParamSpec> specs(kParams);
    for (const auto& problem : hba::core::roundTripTextProblems(
             specs, [](const ParamSpec& s, float v) { return toNormalised(s, v); },
             [](const ParamSpec& s, float n) { return fromNormalised(s, n); },
             [](const ParamSpec& s, float v) { return formatValue(s, v); },
             [](const ParamSpec& s, const std::string& text) { return parseValueText(s, text); }))
        FAIL_CHECK(problem);
    CHECK(formatValue(spec(ParamId::pad1Speed), 1.0f) == "100%");
    CHECK(formatValue(spec(ParamId::pad1Speed), 0.0f) == "0%");
    INFO("A percentage reads whole unless its row places a point finely, and a value that is not zero never reads 0");
    CHECK(formatValue(spec(macroParam(0)), 0.374f) == "37%");
    CHECK(formatValue(spec(macroParam(0)), 0.004f) == "0.4%");
    CHECK(formatValue(spec(ParamId::swing), 0.0f) == "0%");
    CHECK(formatValue(spec(ParamId::pad1Start), 0.034f) == "3.4%");
    CHECK(formatValue(spec(ParamId::pad1Start), 0.0f) == "0.0%");
    CHECK(formatValue(spec(ParamId::tempo), 96.0f) == "96.0 BPM");
    CHECK(formatValue(spec(ParamId::pad2Mode), 2.0f) == "Loop");
    CHECK(parseValueText(spec(ParamId::tempo), "120 bpm") == 120.0f);
    CHECK(parseValueText(spec(ParamId::pad1Speed), "200%") == 2.0f);
    CHECK(parseValueText(spec(ParamId::pad1Engine), "spectral") == 3.0f);
    CHECK(parseValueText(spec(ParamId::pad4Choke), "3") == 3.0f);
    CHECK_FALSE(parseValueText(spec(ParamId::pad1Tune), "loud").has_value());
    INFO("Output's floor reads and types as silence");
    CHECK(formatValue(spec(ParamId::level), kOutputMinDb) == "-inf dB");
    CHECK(formatValue(spec(ParamId::level), kOutputMinDb + .1f) == "-59.9 dB");
    for (const auto* typed : {"-inf", "-INF dB", " off ", "-\xe2\x88\x9e", "-infinity"})
        CHECK(parseValueText(spec(ParamId::level), typed) == kOutputMinDb);
    CHECK(parseValueText(spec(ParamId::level), "-59.9 dB") == -59.9f);
    INFO("The output's middle is -18 dB, as the audition level's was");
    CHECK_THAT(fromNormalised(spec(ParamId::level), 0.5f), WithinAbs(-18.0, 0.01));
    INFO("Speed's middle is 100% and its quarter a quarter speed, as Kymogram's");
    CHECK_THAT(fromNormalised(spec(ParamId::pad1Speed), 0.5f), WithinAbs(1.0, 1e-6));
    CHECK_THAT(fromNormalised(spec(ParamId::speed), 0.25f), WithinAbs(0.25, 1e-6));
}

TEST_CASE("Every parameter has one sentence and every sentence a parameter", "[params]") {
    const std::span<const ParamSpec> specs(kParams);
    for (const auto& problem : hba::core::helpProblems(specs, kParamHelp))
        FAIL_CHECK("param_help.h: " << problem);
    for (const auto& s : kParams) {
        const auto text = hba::core::describe(kParamHelp, s.key);
        INFO(s.key);
        CHECK_FALSE(text.empty());
        CHECK(text.size() <= 120);
        CHECK(text.back() == '.');
    }
}

namespace {
bool ordered(const Region& r, double m) {
    constexpr double eps = 1e-12;
    return r.start >= -eps && r.start <= r.loop + eps && r.loop + m <= r.end + eps && r.end <= 1.0 + eps;
}
double moved(const Region& r, double s, double l, double e, bool looping) {
    const double ds = r.start - s, dl = r.loop - l, de = r.end - e;
    return ds * ds + de * de + (looping ? dl * dl : 0.0);
}
} // namespace

TEST_CASE("A region in order plays as set", "[region]") {
    const double m = minRegionLength(48000);
    for (const bool looping : {false, true}) {
        CHECK(playedRegion(0.0, 0.0, 1.0, looping, m) == Region{0.0, 0.0, 1.0});
        const auto r = playedRegion(0.1, 0.4, 0.8, looping, m);
        CHECK_THAT(r.start, WithinAbs(0.1, 1e-15));
        CHECK_THAT(r.loop, WithinAbs(0.4, 1e-15));
        CHECK_THAT(r.end, WithinAbs(0.8, 1e-15));
    }
}

TEST_CASE("Points that cross play where they meet, and a moved point pushes nothing", "[region]") {
    const double m = 0.01;
    INFO("Start dragged past End: both play at their middle, the region the shortest it can be");
    const auto crossed = playedRegion(0.7, 0.0, 0.5, false, m);
    CHECK_THAT(crossed.start, WithinAbs((0.7 + 0.5 - m) / 2, 1e-12));
    CHECK_THAT(crossed.end - crossed.start, WithinAbs(m, 1e-12));
    INFO("Loop before Start in Loop mode: the two meet at their middle; End stays where it is set");
    const auto early = playedRegion(0.4, 0.2, 0.9, true, m);
    CHECK_THAT(early.start, WithinAbs(0.3, 1e-12));
    CHECK_THAT(early.loop, WithinAbs(0.3, 1e-12));
    CHECK_THAT(early.end, WithinAbs(0.9, 1e-12));
    INFO("Outside Loop mode, Loop takes no part: it sits at the nearest place inside the region");
    const auto free = playedRegion(0.4, 0.95, 0.6, false, m);
    CHECK_THAT(free.start, WithinAbs(0.4, 1e-12));
    CHECK_THAT(free.end, WithinAbs(0.6, 1e-12));
    CHECK_THAT(free.loop, WithinAbs(0.6 - m, 1e-12));
}

TEST_CASE("The played region is the nearest region in order", "[region]") {
    std::mt19937 rng(42);
    std::uniform_real_distribution<double> u(-0.1, 1.1);
    const double m = 0.02;
    constexpr int grid = 60;
    for (int trial = 0; trial < 300; ++trial) {
        const double s = u(rng), l = u(rng), e = u(rng);
        for (const bool looping : {false, true}) {
            const auto r = playedRegion(s, l, e, looping, m);
            INFO("set " << s << " " << l << " " << e << (looping ? " looping" : ""));
            REQUIRE(ordered(r, m));
            const double got = moved(r, s, l, e, looping);
            // No region in order on a fine grid is nearer.
            double best = std::numeric_limits<double>::max();
            for (int a = 0; a <= grid; ++a)
                for (int c = 0; c <= grid; ++c) {
                    const double ts = a / double(grid), te = c / double(grid);
                    if (ts + m > te)
                        continue;
                    if (!looping) {
                        best = std::min(best, (ts - s) * (ts - s) + (te - e) * (te - e));
                        continue;
                    }
                    for (int b = 0; b <= grid; ++b) {
                        const double tl = b / double(grid);
                        if (tl < ts || tl + m > te)
                            continue;
                        best = std::min(best, (ts - s) * (ts - s) + (tl - l) * (tl - l) + (te - e) * (te - e));
                    }
                }
            CHECK(got <= best + 1e-12);
        }
    }
}

TEST_CASE("A region is always in order, whatever it is given", "[region]") {
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    for (const bool looping : {false, true}) {
        CHECK(ordered(playedRegion(nan, nan, nan, looping, 0.01), 0.01));
        CHECK(ordered(playedRegion(-inf, inf, -inf, looping, 0.01), 0.01));
        CHECK(ordered(playedRegion(0.5, 0.5, 0.5, looping, nan), 1.0));
        CHECK(playedRegion(0.3, 0.6, 0.9, looping, 1.0) == Region{0.0, 0.0, 1.0});
    }
    INFO("A file shorter than the shortest region plays whole");
    CHECK(minRegionLength(10) == 1.0);
    CHECK(minRegionLength(6400) == 0.01);
    Params p;
    p[ParamId::pad2Start] = 0.9f;
    p[ParamId::pad2End] = 0.1f;
    CHECK(ordered(padRegion(p, 1, 48000), minRegionLength(48000)));
}

TEST_CASE("Classic reads like tape and the other engines keep Speed and pitch apart", "[region]") {
    CHECK(readSpeed(PadEngine::classic, 0.0, 1.0) == Reading{1.0, 1.0});
    INFO("Speed is the head's pace, not a length: 2 is twice as fast, where a Stretch of 2 was twice as slow");
    CHECK_THAT(readSpeed(PadEngine::classic, 12.0, 1.0).step, WithinAbs(2.0, 1e-12));
    CHECK_THAT(readSpeed(PadEngine::classic, 12.0, 0.5).step, WithinAbs(1.0, 1e-12));
    CHECK_THAT(readSpeed(PadEngine::classic, 12.0, 0.5).pitch, WithinAbs(1.0, 1e-12));
    for (const auto engine : {PadEngine::granular, PadEngine::additive, PadEngine::spectral}) {
        const auto r = readSpeed(engine, 12.0, 0.5);
        CHECK_THAT(r.step, WithinAbs(0.5, 1e-12));
        CHECK_THAT(r.pitch, WithinAbs(2.0, 1e-12));
        INFO("At 0 the resynthesis engines freeze and still sound at their pitch");
        CHECK(readSpeed(engine, -12.0, 0.0) == Reading{0.0, 0.5});
    }
    INFO("At 0 Classic is a stopped tape");
    CHECK(readSpeed(PadEngine::classic, 7.0, 0.0) == Reading{0.0, 0.0});
    CHECK(readSpeed(PadEngine::classic, 0.0, std::numeric_limits<double>::quiet_NaN()) == Reading{1.0, 1.0});
    Params p;
    p[ParamId::pad1Tune] = 5.0f;
    p[ParamId::tune] = -2.0f;
    p[ParamId::pad1Speed] = 2.0f;
    p[ParamId::speed] = 0.5f;
    CHECK(padTune(p, 0) == 3.0);
    CHECK(padSpeed(p, 0) == 1.0);
}
