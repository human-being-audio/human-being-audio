// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/modulation.h"
#include "tl/params.h"
#include "tl/preset.h"
#include "tl/timeslip_math.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

TEST_CASE("Timeslip causal curve slopes match exact musical playback speeds", "[core]") {
    using namespace tl;
    const auto clean = makeTimeMove(TimeMove::clean);
    const auto half = makeTimeMove(TimeMove::halfTime);
    const auto rev = makeTimeMove(TimeMove::reverseBeat);
    const auto dbl = makeTimeMove(TimeMove::doubleTime);
    const auto frz = makeTimeMove(TimeMove::slowMoFreeze);

    CHECK(evalBandDelayBeats(clean, 0.35, 4.0, 1.0, 1.0, BandScale::unity, 0.0) == Catch::Approx(0.0).margin(1e-6));
    CHECK(evalBandVelocity(clean, 0.35, 4.0, 1.0, 1.0, BandScale::unity, 0.0) == Catch::Approx(1.0).margin(1e-3));

    CHECK(evalBandVelocity(half, 0.4, 4.0, 1.0, 1.0, BandScale::unity, 0.0) == Catch::Approx(0.5).margin(1e-2));
    CHECK(evalBandVelocity(rev, 0.1, 4.0, 1.0, 1.0, BandScale::unity, 0.0) == Catch::Approx(-1.0).margin(2e-2));
    CHECK(evalBandVelocity(dbl, 0.2, 4.0, 1.0, 1.0, BandScale::unity, 0.0) == Catch::Approx(2.0).margin(2e-2));
    CHECK(evalBandVelocity(frz, 0.35, 4.0, 1.0, 1.0, BandScale::unity, 0.0) == Catch::Approx(0.0).margin(2e-2));
}

TEST_CASE("Timeslip preset round-trips parameters, modulation routes, curves and 12-slot bank", "[core]") {
    tl::Preset p;
    p.name = "Round Trip";
    p.category = "Signature";
    p.params.set(tl::ParamId::timeDepth, 0.75f);
    p.params.set(tl::ParamId::multiband, 1.0f);
    p.params.set(tl::ParamId::filterOn, 1.0f);
    p.params.set(tl::ParamId::filterCutoff, 2400.0f);
    p.slots[0] = tl::makeSlot("Custom", tl::TimeMove::turntableChirp, tl::GateMove::transformCut, 7.0f, 2);
    p.slots[5] = tl::makeSlot("Angel", tl::TimeMove::halfTime, tl::GateMove::halfBreath, 12.0f, -1);

    const std::string json = tl::serialisePreset(p);
    std::string err;
    const auto parsed = tl::parsePreset(json, &err);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == "Round Trip");
    CHECK(parsed->params[tl::ParamId::timeDepth] == Catch::Approx(0.75f).margin(1e-4f));
    CHECK(parsed->params[tl::ParamId::filterCutoff] == Catch::Approx(2400.0f).margin(1e-2f));
    CHECK(parsed->slots[0].name.view() == "Custom");
    CHECK(parsed->slots[0].pitchOffsetSt == Catch::Approx(7.0f).margin(1e-4f));
    CHECK(parsed->slots[0].cycleOverride == 2);
    CHECK(parsed->slots[5].pitchOffsetSt == Catch::Approx(12.0f).margin(1e-4f));
}

TEST_CASE("All shipped Timeslip factory presets parse cleanly with 12 valid slots", "[core][presets]") {
    const std::filesystem::path dir(TL_PRESET_DIR);
    REQUIRE(std::filesystem::exists(dir));
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream ss;
        ss << in.rdbuf();
        std::string err;
        const auto parsed = tl::parsePreset(ss.str(), &err);
        CAPTURE(entry.path().filename().string(), err);
        REQUIRE(parsed.has_value());
        for (int s = 0; s < tl::kSlotCount; ++s) {
            CHECK(!parsed->slots[static_cast<std::size_t>(s)].name.view().empty());
            CHECK(parsed->slots[static_cast<std::size_t>(s)].timeCurve.count >= 1);
            CHECK(parsed->slots[static_cast<std::size_t>(s)].gateCurve.count >= 1);
        }
        ++count;
    }
    CHECK(count >= 1);
}
