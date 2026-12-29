// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/modulation.h"
#include "tl/params.h"
#include "tl/preset.h"
#include "tl/splice.h"
#include "tl/timeslip_math.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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

TEST_CASE("An eight-second Half-Time sweep follows its stored line to within 1e-8 sample", "[core][precision]") {
    using namespace tl;
    constexpr int length = 8 * 48000;
    const auto half = makeTimeMove(TimeMove::halfTime);
    const double end = half.points[1].x;
    double peak = 0.0;
    for (int i = 0; i < end * length; i += 293) {
        const double phase = static_cast<double>(i) / length;
        const double beats = evalBandDelayBeats(half, phase, 16.0, 1.0, 1.0, BandScale::unity, 0.0);
        peak = std::max(peak, std::abs(beats * 24000.0 - i / (2.0 * end)));
    }
    CHECK(peak < 1.0e-8);
    const auto step = hba::dsp::curves::square();
    CHECK(evalBandDelayBeats(step, std::nextafter(0.5, 0.0), 16, 1, 1, BandScale::unity, 0) == 0.0);
    CHECK(evalBandDelayBeats(step, 0.5, 16, 1, 1, BandScale::unity, 0) == 16.0);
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

TEST_CASE("The Splice mask wraps and a hard edge includes the downbeat exactly once", "[core][splice]") {
    using namespace tl;
    Splice splice = spliceFrom(Params::defaults());
    splice.edge = 0.0;
    CHECK(splice.weight(0.75) == 1.0);
    CHECK(splice.weight(0.0) == 0.0);
    splice.center = 0.0;
    splice.edge = 0.5;
    CHECK(splice.weight(0.90625) == Catch::Approx(0.5));
    CHECK(splice.weight(0.09375) == Catch::Approx(0.5));
    CHECK(splice.weight(0.0) == 1.0);
    CHECK(splice.weight(0.125) == 0.0);
    splice.width = 1.0;
    CHECK(splice.weight(0.5) == 1.0);

    const auto base = makeSlot("Live", TimeMove::clean);
    const auto donor = makeSlot("Repeat", TimeMove::quarterRepeat, GateMove::beat4Drop);
    splice.amount = 1.0;
    splice.offset = -0.125;
    CHECK(splice.delay(base, donor, 0.1, 4.0, 1.0, 1.0, BandScale::unity, 0.0) == Catch::Approx(3.0));
    CHECK(splice.delay(base, donor, 0.1, 4.0, 1.0, 1.0, BandScale::bypass, 0.0) == 0.0);
    CHECK(splice.gain(base, donor, 0.1, 1.0) == 1.0);
    splice.gate = 1.0;
    CHECK(splice.gain(base, donor, 0.1, 0.75) == Catch::Approx(0.25));
    CHECK(splice.gain(base, donor, 0.1, 0.0) == 1.0);
}

TEST_CASE("Pre-Splice presets start neutral and all continuous Splice controls are routable", "[core][splice]") {
    using namespace tl;
    auto old = parsePreset(R"({"format":"timeslip-preset","version":1,"params":{"timeDepth":0.5}})");
    REQUIRE(old.has_value());
    CHECK(old->params[ParamId::timeDepth] == 0.5f);
    for (const auto& row : kParams) {
        if (row.section != Section::splice)
            continue;
        CAPTURE(row.key);
        CHECK(old->params[row.id] == row.def);
        CHECK(modDestFor(row.id).has_value() == (row.kind == ParamKind::continuous));
        old->params.set(row.id, row.max);
    }
    old->routes[3] = makeRoute(ModSource::mod2, ParamId::spliceGate, -0.5f);
    const auto restored = parsePreset(serialisePreset(*old));
    REQUIRE(restored.has_value());
    CHECK(restored->params == old->params);
    CHECK(restored->routes[3] == old->routes[3]);
}

TEST_CASE("A hard Splice cut never changes velocity ahead of a jump or a donor wrap", "[core][splice]") {
    using namespace tl;
    const auto live = makeSlot("Live", TimeMove::clean);
    auto flat = live;
    flat.timeCurve.points[0].y = 0.0f;
    Splice window{1.0, 0.5, 0.5, 0.0};
    for (double phase : {0.2495, 0.25, 0.7495, 0.75}) {
        CAPTURE(phase);
        CHECK(window.velocity(live, flat, phase, 4, 1, 1, BandScale::unity, 0) == 1.0);
    }
    window.offset = 0.5;
    const auto half = makeSlot("Half", TimeMove::halfTime);
    CHECK(window.velocity(live, half, 0.4995, 4, 1, 1, BandScale::unity, 0) == Catch::Approx(0.5).margin(0.001));
}

TEST_CASE("Pad Scan walks every slot from its own origin and closes the loop", "[core][scan]") {
    using namespace tl;
    const auto& row = spec(ParamId::padScan);
    CHECK_FALSE(row.featured);
    CHECK(row.automatable);
    CHECK(row.versionHint == 3);
    CHECK(row.modReach == 12.0f);
    CHECK(formatValue(row, 8.25f) == "8.25");
    for (int n = 0; n <= kSlotCount; ++n) {
        const auto scan = padScan(10, n == kSlotCount ? 12.0 : n + 0.25);
        CHECK(scan.first == (10 + n) % kSlotCount);
        CHECK(scan.second == (11 + n) % kSlotCount);
        CHECK(scan.mix == (n == kSlotCount ? 0.0 : 0.25));
    }
    Preset patch;
    patch.params.set(ParamId::padScan, 11.75f);
    patch.routes[0] = makeRoute(ModSource::window, ParamId::padScan, 0.5f);
    patch.routes[1] = makeRoute(ModSource::macro8, ParamId::spliceAmount, 0.5f, {}, ModSource::window);
    const auto restored = parsePreset(serialisePreset(patch));
    REQUIRE(restored.has_value());
    CHECK(restored->params[ParamId::padScan] == 11.75f);
    CHECK(restored->routes == patch.routes);
    CHECK_FALSE(Matrix::bipolar(ModSource::window));
}

TEST_CASE("Pad Scan blends both offset curves before the mask and ignores a double-rate wrap", "[core][scan]") {
    using namespace tl;
    const auto live = makeSlot("Live", TimeMove::clean);
    const auto half = makeSlot("Half", TimeMove::halfTime, GateMove::beat4Drop);
    Splice splice{0.5, 0.0, 0.25, 0.5, -0.125, 0.0, 0.5, &half, 0.25};
    CHECK(splice.delay(live, live, 0.09375, 4, 1, 1, BandScale::unity, 0) ==
          Catch::Approx(4 * 0.96875 * 0.5 * 0.25 * 0.5 * 0.5).margin(2.0e-5));
    CHECK(splice.gain(live, live, 0.09375, 0.8) == Catch::Approx(1.0 - 0.8 * 0.25 * 0.5 * 0.5));
    splice.width = 1.0;
    splice.amount = 1.0;
    CHECK(splice.velocity(live, live, 0.6245, 4, 1, 1, BandScale::doubleRate, 0) == Catch::Approx(0.875).margin(0.001));
}

TEST_CASE("An unspliced double-rate pad also measures velocity on its own side of half a cycle", "[core][scan]") {
    using namespace tl;
    const auto half = makeSlot("Half", TimeMove::halfTime);
    CHECK(evalBandVelocity(half.timeCurve, 0.4995, 4, 1, 1, BandScale::doubleRate, 0) ==
          Catch::Approx(0.5).margin(0.001));
    CHECK(Splice{}.velocity(half, half, 0.4995, 4, 1, 1, BandScale::doubleRate, 0) == Catch::Approx(0.5).margin(0.001));
}

TEST_CASE("Air and Brake round trip as a source, depth control and destinations", "[core][air]") {
    using namespace tl;
    Preset patch;
    patch.params.set(ParamId::bodyShift, -5.25f);
    patch.routes[2] = makeRoute(ModSource::brake, ParamId::bodyShift, 0.5f);
    patch.params.set(ParamId::airEdge, 6144.0f);
    patch.params.set(ParamId::airReturn, 0.375f);
    patch.routes[0] = makeRoute(ModSource::brake, ParamId::airEdge, -0.25f);
    patch.routes[1] = makeRoute(ModSource::mod3, ParamId::airReturn, 0.5f, {}, ModSource::brake);
    const auto restored = parsePreset(serialisePreset(patch));
    REQUIRE(restored.has_value());
    CHECK(restored->routes == patch.routes);
    CHECK(restored->params[ParamId::bodyShift] == -5.25f);
    CHECK(restored->params[ParamId::airEdge] == 6144.0f);
    CHECK(restored->params[ParamId::airReturn] == 0.375f);
    CHECK_FALSE(Matrix::bipolar(ModSource::brake));
    CHECK(static_cast<int>(ModSource::window) == 20);
    CHECK(static_cast<int>(ModSource::brake) == 21);
    CHECK(static_cast<int>(ParamId::airReturn) == 129);
    CHECK(static_cast<int>(ParamId::airEdge) == 130);
    CHECK(static_cast<int>(ParamId::bodyShift) == 131);
    for (const auto id : {ParamId::airReturn, ParamId::airEdge, ParamId::bodyShift}) {
        CHECK_FALSE(spec(id).featured);
        CHECK(spec(id).automatable);
        REQUIRE(modDestFor(id).has_value());
    }
}

TEST_CASE("A saved hit can drive a destination, scale a route and take modulation on its own tail", "[core][tapehit]") {
    using namespace tl;
    CHECK(static_cast<int>(ModSource::tapeHit) == 22);
    CHECK(static_cast<int>(ParamId::hitTail) == 132);
    CHECK(static_cast<int>(ParamId::hitLead) == 133);
    CHECK_FALSE(spec(ParamId::hitLead).featured);
    CHECK(spec(ParamId::hitLead).automatable);
    REQUIRE(modDestFor(ParamId::hitLead).has_value());
    CHECK_FALSE(Matrix::bipolar(ModSource::tapeHit));
    CHECK_FALSE(spec(ParamId::hitTail).featured);
    CHECK(spec(ParamId::hitTail).automatable);
    REQUIRE(modDestFor(ParamId::hitTail).has_value());
    Preset patch;
    patch.params.set(ParamId::hitTail, 325.5f);
    patch.params.set(ParamId::hitLead, 36.75f);
    patch.routes[3] = makeRoute(ModSource::mod1, ParamId::hitLead, 0.6f);
    patch.routes[0] = makeRoute(ModSource::tapeHit, ParamId::filterCutoff, 0.75f);
    patch.routes[1] = makeRoute(ModSource::mod2, ParamId::tilt, -0.5f, {}, ModSource::tapeHit);
    patch.routes[2] = makeRoute(ModSource::macro1, ParamId::hitTail, 0.375f);
    const auto saved = serialisePreset(patch);
    CHECK(saved.find("Tape Hit") != std::string::npos);
    const auto restored = parsePreset(saved);
    REQUIRE(restored.has_value());
    CHECK(restored->routes == patch.routes);
    CHECK(restored->params[ParamId::hitTail] == 325.5f);
    CHECK(restored->params[ParamId::hitLead] == 36.75f);
}
