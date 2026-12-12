// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pf/cubes.h"
#include "pf/modulation.h"
#include "pf/modulators.h"
#include "pf/params.h"
#include "pf/preset.h"
#include "pf/renamed.h"
#include "pf/response.h"

#include <hba/core/test/renamed.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

TEST_CASE("Parameter table maps, formats and parses every value back", "[core]") {
    for (int i = 0; i < pf::kParamCount; ++i) {
        const auto id = static_cast<pf::ParamId>(i);
        const auto& s = pf::spec(id);
        REQUIRE(pf::findParam(s.key) == id);
        const float norm = pf::toNormalised(s, s.def);
        REQUIRE(norm >= 0.0f);
        REQUIRE(norm <= 1.0f);
        REQUIRE(pf::fromNormalised(s, norm) == Catch::Approx(s.def).margin(1e-3f));
        // What a value shows reads back as the value it shows (typed in the editor or the host).
        for (const float t : {0.0f, 0.13f, 0.5f, 0.87f, 1.0f}) {
            const float v = pf::fromNormalised(s, t);
            const auto text = pf::formatValue(s, v);
            REQUIRE(!text.empty());
            const auto back = pf::parseValueText(s, text);
            CAPTURE(s.key, v, text);
            REQUIRE(back.has_value());
            REQUIRE(pf::formatValue(s, *back) == text);
        }
    }
    CHECK(pf::formatValue(pf::spec(pf::ParamId::subSplit), 110.0f).rfind("110 Hz", 0) == 0);
    CHECK(pf::parseValueText(pf::spec(pf::ParamId::freq), "-12 st") == Catch::Approx(-12.0f));
    CHECK(pf::parseValueText(pf::spec(pf::ParamId::envRelease), "0.5 s") == Catch::Approx(500.0f));
    CHECK(pf::parseValueText(pf::spec(pf::ParamId::quality), "8") == Catch::Approx(2.0f));
    CHECK(pf::parseValueText(pf::spec(pf::ParamId::drivePos), "between") == Catch::Approx(1.0f));
    CHECK(pf::formatValue(pf::spec(pf::ParamId::mod1Speed), 1.5f) == std::string("\xc3\x97") + "1.5");
}

TEST_CASE("Host order: eight macros first, 40 automatable in whole banks, the rest setup", "[core]") {
    int automatable = 0;
    for (const auto& s : pf::kParams)
        automatable += s.automatable ? 1 : 0;
    CHECK(automatable == pf::kAutomatableCount);
    CHECK(automatable <= 64);
    CHECK(automatable % 8 == 0);
    for (int k = 0; k < pf::kMacroCount; ++k) {
        CHECK(static_cast<int>(pf::macroParam(k)) == k);
        CHECK(pf::spec(pf::macroParam(k)).def == 0.0f);
        CHECK_FALSE(pf::modDestFor(pf::macroParam(k)).has_value());
    }
    CHECK_FALSE(pf::spec(pf::ParamId::quality).automatable);
    CHECK(pf::spec(pf::ParamId::mod4Speed).automatable);
}

TEST_CASE("Key and Bend track Freq one semitone per semitone at +100%", "[core]") {
    auto params = pf::Params::defaults();
    pf::ModRoutes routes{};
    routes[0] = pf::makeRoute(pf::ModSource::key, pf::ParamId::freq, pf::kKeyFreqAmount);
    routes[1] = pf::makeRoute(pf::ModSource::bend, pf::ParamId::freq, pf::kBendFreqAmount);
    pf::ModSourceValues sources{};
    sources[static_cast<std::size_t>(pf::ModSource::key)] = pf::keySourceValue(53.0); // F3: 24 st above F1
    sources[static_cast<std::size_t>(pf::ModSource::bend)] = pf::bendSourceValue(-2.0);
    const auto played = pf::applySums(params, pf::modSums(routes, sources));
    CHECK(played[pf::ParamId::freq] == Catch::Approx(22.0f).margin(1e-5f));
    // Before any note Key is 0: F1, the poles where Freq puts them.
    CHECK(pf::keySourceValue(pf::kKeyRootMidi) == 0.0);
    // High notes track past Freq's set range (+-48): C7 (MIDI 96) is 67 st above F1, from a Freq set to +12.
    params[pf::ParamId::freq] = 12.0f;
    sources[static_cast<std::size_t>(pf::ModSource::key)] = pf::keySourceValue(96.0);
    sources[static_cast<std::size_t>(pf::ModSource::bend)] = 0.0;
    CHECK(pf::applySums(params, pf::modSums(routes, sources))[pf::ParamId::freq] == Catch::Approx(79.0f).margin(1e-4f));
}

TEST_CASE("Routes with no response map play exactly what the source sends", "[core]") {
    auto params = pf::Params::defaults();
    pf::ModRoutes routes = pf::defaultRoutes();
    pf::ModSourceValues sources{};
    for (std::size_t s = 1; s < sources.size(); ++s)
        sources[s] = pf::kModSources[s].bipolar ? 0.37 - 0.05 * static_cast<double>(s) : 0.05 * static_cast<double>(s);
    std::array<float, pf::kModSlotCount> sends{};
    (void)pf::modSums(routes, sources, sends);
    for (std::size_t r = 0; r < routes.size(); ++r) {
        const auto& route = routes[r];
        const double expected =
            route.active() ? sources[static_cast<std::size_t>(route.source)] * static_cast<double>(route.amount) : 0.0;
        CHECK(static_cast<double>(sends[r]) == static_cast<double>(static_cast<float>(expected)));
    }
    // Nothing routed: every destination plays its value as set, exactly.
    const auto rest = pf::applySums(params, pf::modSums(pf::ModRoutes{}, sources));
    CHECK(rest == params);
}

TEST_CASE("Both stereo offsets match independent lattice evaluations throughout a morph", "[core]") {
    pf::PreparedCube cube;
    pf::ImprintData imprint;
    imprint.setSlot(2, pf::cubeAt(0).corners[3]);
    for (int i = 0; i < pf::kNumCubes; ++i) {
        cube.prepare(i, &imprint);
        for (int topo = 0; topo < 3; ++topo) {
            for (float x : {0.0f, 0.29f, 0.77f, 1.0f}) {
                CAPTURE(i, topo, x);
                const float spread = 5.0f * x;
                pf::ResolvedLattice right;
                auto left = cube.resolve(x, 1.0f - x, x, 23.0f, 0.8f, -0.68f, -spread, 6, topo, &right);
                for (const auto* channel : {&left, &right}) {
                    const auto expected = pf::resolveLattice(i, x, 1.0f - x, x, 23.0f, 0.8f, -0.68f,
                                                             channel == &left ? -spread : spread, &imprint, 6, topo);
                    CHECK(channel->stages == expected.stages);
                    CHECK(channel->makeupLinear == expected.makeupLinear);
                }
            }
        }
    }
}

TEST_CASE("All factory cubes resolve strictly inside the unit circle and draw finite responses", "[core]") {
    for (int c = 0; c < pf::kNumCubes; ++c) {
        for (float x : {0.0f, 0.5f, 1.0f}) {
            for (float y : {0.0f, 0.5f, 1.0f}) {
                for (float z : {0.0f, 1.0f}) {
                    const auto lat = pf::resolveLattice(c, x, y, z, 0.0f, 1.0f, 0.5f, 2.0f);
                    REQUIRE(std::isfinite(lat.makeupLinear));
                    for (const auto& s : lat.stages) {
                        const auto zp = pf::response::zPoint(s, 48000.0);
                        REQUIRE(zp.poleR > 0.0f);
                        REQUIRE(zp.poleR < 1.0f);
                        REQUIRE(std::isfinite(zp.poleTheta));
                    }
                    const auto h = pf::response::latticeResponse(lat, {}, 1000.0, 192000.0);
                    REQUIRE(std::isfinite(std::abs(h)));
                }
            }
        }
    }
}

TEST_CASE("All 12 cubes x 8 corners x 3 topologies have bounded passband auto-makeup", "[core]") {
    constexpr double fs = 192000.0; // 4x oversampled 48 kHz
    for (int c = 0; c < pf::kNumCubes; ++c) {
        for (int topo = 0; topo < 3; ++topo) {
            for (float z : {0.0f, 1.0f}) {
                for (float y : {0.0f, 1.0f}) {
                    for (float x : {0.0f, 1.0f}) {
                        const auto lat =
                            pf::resolveLattice(c, x, y, z, 0.0f, 0.55f, 0.0f, 0.0f, nullptr, pf::kNumStages, topo);
                        pf::response::LatticeSetting setting;
                        setting.topology = static_cast<pf::Topology>(topo);
                        double linPow = 0.0;
                        double maxDb = -200.0;
                        constexpr int kProbes = 25;
                        for (int i = 0; i < kProbes; ++i) {
                            const double t = static_cast<double>(i) / static_cast<double>(kProbes - 1);
                            const double hz = 75.0 * std::pow(12500.0 / 75.0, t);
                            const double lin = std::abs(pf::response::latticeResponse(lat, setting, hz, fs));
                            const double db = 20.0 * std::log10(std::max(lin, 1.0e-6));
                            REQUIRE(std::isfinite(db));
                            maxDb = std::max(maxDb, db);
                            linPow += lin * lin;
                        }
                        const double rmsDb = 10.0 * std::log10(std::max(linPow / kProbes, 1e-12));
                        INFO("cube=" << c << " topo=" << topo << " (" << x << "," << y << "," << z
                                     << ") rmsDb=" << rmsDb << " maxDb=" << maxDb);
                        REQUIRE(rmsDb > -10.0);
                        REQUIRE(rmsDb < 10.0);
                        REQUIRE(maxDb < 28.0);
                    }
                }
            }
        }
    }
}

TEST_CASE("Preset JSON round-trips parameters, routes with maps, macro names, curves and imprint", "[core]") {
    pf::Preset p;
    p.name = "Roundtrip";
    p.category = "Neuro";
    p.params[pf::ParamId::morphX] = 0.77f;
    p.params[pf::ParamId::cube] = 7.0f;
    p.params[pf::ParamId::mod1Shape] = static_cast<float>(pf::ModShape::custom);
    p.curves[0] = hba::dsp::curves::triangle();
    p.routes = {};
    p.routes[0] = pf::makeRoute(pf::ModSource::mod1, pf::ParamId::freq, 0.25f);
    p.routes[1] = pf::makeRoute(pf::ModSource::macro3, pf::ParamId::res, -0.5f,
                                hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                      {0.5f, 0.75f, 0.0f, hba::dsp::Segment::line},
                                                      {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}));
    p.macroNames = {"Vowel", "Throat", "Bite", "", "", "", "", "Width"};
    p.imprint.active = true;
    p.imprint.corner = pf::cubeAt(0).corners[0];

    const auto text = pf::serialisePreset(p);
    std::string err;
    const auto loaded = pf::parsePreset(text, &err);
    REQUIRE(loaded.has_value());
    CHECK(loaded->name == "Roundtrip");
    CHECK(loaded->params[pf::ParamId::morphX] == Catch::Approx(0.77f).margin(1e-6f));
    CHECK(loaded->curves[0] == p.curves[0]);
    CHECK(loaded->routes == p.routes);
    CHECK(loaded->macroNames == p.macroNames);
    CHECK(loaded->imprint.active);
    CHECK(loaded->imprint.corner.stages[0].poleHz == Catch::Approx(p.imprint.corner.stages[0].poleHz));
    // Session strings keep every slot in place.
    CHECK(pf::parseRoutes(pf::serialiseRoutes(p.routes)) == p.routes);
    CHECK(pf::parseMacroNames(pf::serialiseMacroNames(p.macroNames)) == p.macroNames);
}

TEST_CASE("Every factory preset loads with eight named macros, its expression routes and free slots", "[core]") {
    std::set<std::string> names;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(PF_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        std::string error;
        const auto preset = pf::parsePreset(text.str(), &error);
        CAPTURE(entry.path().filename().string(), error);
        REQUIRE(preset.has_value());
        ++count;
        CHECK(names.insert(preset->name).second);
        for (int k = 0; k < pf::kMacroCount; ++k) {
            CHECK(!preset->macroNames[static_cast<std::size_t>(k)].empty());
            CHECK(preset->params[pf::macroParam(k)] == 0.0f);
            const bool routed = std::any_of(preset->routes.begin(), preset->routes.end(), [k](const pf::ModRoute& r) {
                return r.active() && r.source == pf::macroSource(k);
            });
            CHECK(routed);
        }
        const auto used = std::count_if(preset->routes.begin(), preset->routes.end(),
                                        [](const pf::ModRoute& r) { return r.active(); });
        CHECK(used <= pf::kModSlotCount - 4);
        for (const auto source :
             {pf::ModSource::wheel, pf::ModSource::slide, pf::ModSource::pressure, pf::ModSource::bend}) {
            CHECK(std::any_of(preset->routes.begin(), preset->routes.end(),
                              [source](const pf::ModRoute& r) { return r.active() && r.source == source; }));
        }
    }
    CHECK(count == 50);
}

TEST_CASE("Burg LPC audio imprint recovers synthetic formant frequency", "[core]") {
    constexpr double fs = 48000.0;
    constexpr int n = 4096;
    std::vector<float> audio(n, 0.0f);
    // Synthesise a crisp multi-formant signal centred strongly at 1200 Hz + 2800 Hz.
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / fs;
        const double env = std::exp(-t * 4.0);
        audio[static_cast<std::size_t>(i)] =
            static_cast<float>(env * (0.7 * std::sin(2.0 * 3.141592653589793 * 1200.0 * t) +
                                      0.45 * std::sin(2.0 * 3.141592653589793 * 2800.0 * t) +
                                      0.25 * std::sin(2.0 * 3.141592653589793 * 480.0 * t)));
    }
    const auto corner = pf::imprintFromAudio(audio, fs);
    bool found1200 = false;
    bool found2800 = false;
    for (const auto& st : corner.stages) {
        REQUIRE(std::isfinite(st.poleHz));
        REQUIRE(st.poleHz >= 55.0f);
        REQUIRE(st.poleQ >= 1.2f);
        if (std::abs(st.poleHz - 1200.0f) < 90.0f)
            found1200 = true;
        if (std::abs(st.poleHz - 2800.0f) < 180.0f)
            found2800 = true;
    }
    REQUIRE(found1200);
    REQUIRE(found2800);
}

TEST_CASE("Rebuilt Burg LPC handles DC offset, 192 kHz decimation, and pure sine without duplicate stacking",
          "[core]") {
    // 1) Heavy DC offset + 192 kHz sample rate still recovers 1200 Hz and 2800 Hz formants.
    {
        constexpr double fs = 192000.0;
        constexpr int n = 16384;
        std::vector<float> audio(n, 0.0f);
        for (int i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / fs;
            audio[static_cast<std::size_t>(i)] =
                static_cast<float>(4.5 + 0.6 * std::sin(2.0 * 3.141592653589793 * 1200.0 * t) +
                                   0.45 * std::sin(2.0 * 3.141592653589793 * 2800.0 * t));
        }
        const auto corner = pf::imprintFromAudio(audio, fs);
        bool found1200 = false, found2800 = false;
        for (const auto& st : corner.stages) {
            REQUIRE(std::isfinite(st.poleHz));
            if (std::abs(st.poleHz - 1200.0f) < 120.0f)
                found1200 = true;
            if (std::abs(st.poleHz - 2800.0f) < 220.0f)
                found2800 = true;
        }
        REQUIRE(found1200);
        REQUIRE(found2800);
    }

    // 2) Pure single sine produces 7 distinct sorted stages (no duplicate-pole stacking).
    {
        constexpr double fs = 48000.0;
        constexpr int n = 4096;
        std::vector<float> sine(n, 0.0f);
        for (int i = 0; i < n; ++i)
            sine[static_cast<std::size_t>(i)] =
                static_cast<float>(0.8 * std::sin(2.0 * 3.141592653589793 * 640.0 * static_cast<double>(i) / fs));
        const auto corner = pf::imprintFromAudio(sine, fs);
        for (std::size_t i = 1; i < pf::kNumStages; ++i) {
            REQUIRE(corner.stages[i].poleHz > corner.stages[i - 1].poleHz * 1.05f);
        }
    }
}

TEST_CASE("Multi-corner 4-slot Imprint JSON round-trips cleanly", "[core]") {
    pf::Preset p;
    p.name = "MultiSlot";
    p.category = "Talk";
    p.imprint.setSlot(0, pf::cubeAt(1).corners[0]);
    p.imprint.setSlot(2, pf::cubeAt(3).corners[1]);

    const auto text = pf::serialisePreset(p);
    std::string err;
    const auto loaded = pf::parsePreset(text, &err);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->imprint.slotEnabled(0));
    REQUIRE_FALSE(loaded->imprint.slotEnabled(1));
    REQUIRE(loaded->imprint.slotEnabled(2));
    REQUIRE_FALSE(loaded->imprint.slotEnabled(3));
    REQUIRE(loaded->imprint.active);
    REQUIRE(loaded->imprint.slotCorner(2).stages[0].poleHz == Catch::Approx(pf::cubeAt(3).corners[1].stages[0].poleHz));
}

TEST_CASE("The single-slot imprint fields mirror slot 0 through setSlot and clearSlot", "[core]") {
    pf::ImprintData d;
    const auto& first = pf::cubeAt(1).corners[0];
    const auto& third = pf::cubeAt(3).corners[1];

    d.setSlot(2, third);
    {
        INFO("setSlot(2) must leave the single-slot `active` and `corner` alone: only slot 0 is mirrored in them");
        CHECK_FALSE(d.active);
    }

    d.setSlot(0, first);
    {
        INFO("setSlot(0) must set the single-slot `active` and `corner` too: callers with one corner read those");
        CHECK(d.active);
        CHECK(d.corner == first);
    }

    d.clearSlot(0);
    {
        INFO("clearSlot(0) must clear the single-slot `active` and `corner` with slot 0");
        CHECK_FALSE(d.active);
        CHECK(d.corner == pf::CornerSpec{});
        CHECK(d.slotEnabled(2));
    }
}

TEST_CASE("A preset that names a renamed choice by its old label loads as by its new one", "[core][preset]") {
    for (const auto& renamed : pf::kRenamedLabels) {
        INFO(renamed.was);
        int choices = 0;
        for (std::size_t i = 0; i < pf::kParams.size(); ++i) {
            const auto& s = pf::kParams[i];
            const auto at = std::find(s.choices.begin(), s.choices.end(), renamed.is);
            if (at == s.choices.end())
                continue;
            INFO(s.key);
            pf::Preset preset;
            preset.name = "Renamed";
            preset.params.values[i] = static_cast<float>(at - s.choices.begin());
            const auto json = pf::serialisePreset(preset);
            auto old = hba::core::Json::parse(json);
            REQUIRE(hba::core::test::restoreOldLabel(old, s.key, renamed) == 1);
            const auto now = pf::parsePreset(json);
            const auto then = pf::parsePreset(old.dump());
            REQUIRE(now.has_value());
            REQUIRE(then.has_value());
            CHECK(now->params.values[i] == preset.params.values[i]);
            CHECK(then->params.values == now->params.values);
            ++choices;
        }
        CHECK(choices > 0);
    }
}
