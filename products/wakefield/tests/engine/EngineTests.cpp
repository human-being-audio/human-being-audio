// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "wk/engine.h"

#include <hba/core/test/allocations.h>
#include <hba/core/test/render_clock.h>
#include <hba/core/test/sweep.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace {

double rms(const std::vector<float>& x, std::size_t start = 0) {
    double e = 0.0;
    const std::size_t n = x.size() > start ? x.size() - start : 0;
    if (n == 0)
        return 0.0;
    for (std::size_t i = start; i < x.size(); ++i)
        e += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return std::sqrt(e / static_cast<double>(n));
}

} // namespace

TEST_CASE("Engine processes audio with zero heap allocations and constant latency", "[engine][rt]") {
    wk::Engine engine;
    engine.prepare(48000.0, 256, 48);
    engine.setExecutionMode(wk::ExecutionMode::syncCpu);
    const int lat = engine.latencySamples();
    CHECK(lat > wk::kWavefieldLatencySamples);

    wk::Params p = wk::Params::defaults();
    p[wk::ParamId::mix] = 0.85f;
    p[wk::ParamId::orbitMode] = 1.0f;
    p[wk::ParamId::orbitRate] = 4.0f;

    std::vector<float> L(256, 0.0f), R(256, 0.0f);
    engine.noteOn(60, 0.9f);

    std::size_t allocs = 0, frees = 0;
    {
        hba::core::test::Allocations heap;
        for (int b = 0; b < 6; ++b) {
            for (int i = 0; i < 256; ++i) {
                const float s = 0.25f * std::sin(2.0f * std::numbers::pi_v<float> * 220.0f *
                                                 static_cast<float>(b * 256 + i) / 48000.0f);
                L[static_cast<std::size_t>(i)] = s;
                R[static_cast<std::size_t>(i)] = s;
            }
            engine.process(p, {128.0, b * 256.0 * 128.0 / (60.0 * 48000.0), true}, L.data(), R.data(), 256);
        }
        allocs = heap.allocated();
        frees = heap.freed();
    }
    CHECK(allocs == 0);
    CHECK(frees == 0);
    for (int i = 0; i < 256; ++i) {
        CHECK(std::isfinite(L[static_cast<std::size_t>(i)]));
        CHECK(std::isfinite(R[static_cast<std::size_t>(i)]));
    }
    CHECK(rms(L) > 1.0e-3);
    CHECK(engine.latencySamples() == lat);
}

TEST_CASE("Pure automation motion with zero audio input generates audible Stribeck and Mach-wake sound", "[engine]") {
    wk::Engine engine;
    engine.prepare(48000.0, 256, 64);
    engine.setExecutionMode(wk::ExecutionMode::syncCpu);

    wk::Params p = wk::Params::defaults();
    p[wk::ParamId::surfaceMode] = 1.0f; // Liquid Membrane
    p[wk::ParamId::tension] = 0.20f;
    p[wk::ParamId::bow] = 0.85f;
    p[wk::ParamId::machWake] = 0.90f;
    p[wk::ParamId::grain] = 0.75f;
    p[wk::ParamId::orbitMode] = 2.0f; // Figure-8 Whip
    p[wk::ParamId::orbitRate] = 18.0f;
    p[wk::ParamId::mix] = 1.0f;

    constexpr int total = 4096;
    std::vector<float> L(total, 0.0f), R(total, 0.0f);
    float peakMach = 0.0f;
    for (int off = 0; off < total; off += 256) {
        engine.process(p, {128.0, 0.0, false}, L.data() + off, R.data() + off, 256);
        peakMach = std::max(peakMach, engine.telemetry().machNumber);
    }
    const double level = rms(L, 1024);
    const double db = 20.0 * std::log10(std::max(1.0e-9, level));
    CHECK(peakMach > 1.0f);
    CHECK(db > -45.0);
}

TEST_CASE("Freeze sustains energy with zero additional input and Damp clears the surface", "[engine]") {
    wk::Engine engine;
    engine.prepare(48000.0, 256, 32);
    engine.setExecutionMode(wk::ExecutionMode::syncCpu);

    wk::Params p = wk::Params::defaults();
    p[wk::ParamId::freeze] = 1.0f;
    p[wk::ParamId::mix] = 1.0f;
    p[wk::ParamId::orbitMode] = 0.0f;
    p[wk::ParamId::bow] = 0.0f;
    p[wk::ParamId::machWake] = 0.0f;

    engine.triggerStrike(1.8f);
    std::vector<float> L(4096, 0.0f), R(4096, 0.0f);
    for (int off = 0; off < 4096; off += 256)
        engine.process(p, {128.0, 0.0, false}, L.data() + off, R.data() + off, 256);
    CHECK(rms(L, 2048) > 1.0e-3);

    engine.triggerDamp();
    std::fill(L.begin(), L.end(), 0.0f);
    std::fill(R.begin(), R.end(), 0.0f);
    for (int off = 0; off < 1024; off += 256)
        engine.process(p, {128.0, 0.0, false}, L.data() + off, R.data() + off, 256);
    CHECK(rms(L, 512) < 1.0e-5);
}

TEST_CASE("Every surface mode and clamp shape stays finite across extreme parameter combinations", "[engine]") {
    wk::Engine engine;
    engine.prepare(48000.0, 256, 32);
    engine.setExecutionMode(wk::ExecutionMode::syncCpu);

    const auto modes = hba::core::test::sweep({0, 1, 2, 3});
    const auto clamps = hba::core::test::sweep({0, 1, 2, 3, 4});
    std::vector<float> L(512), R(512);
    for (int mode : modes) {
        for (int clamp : clamps) {
            wk::Params p = wk::Params::defaults();
            p[wk::ParamId::surfaceMode] = static_cast<float>(mode);
            p[wk::ParamId::clampShape] = static_cast<float>(clamp);
            p[wk::ParamId::tension] = 1.0f;
            p[wk::ParamId::stiffness] = 1.0f;
            p[wk::ParamId::crash] = 1.0f;
            p[wk::ParamId::buckle] = 1.0f;
            p[wk::ParamId::clampStiff] = 1.0f;
            p[wk::ParamId::clampDamp] = 1.0f;
            p[wk::ParamId::floquetDepth] = 1.0f;
            p[wk::ParamId::floquetRate] = 400.0f;
            p[wk::ParamId::inputGain] = 24.0f;
            p[wk::ParamId::limit] = 0.0f;

            engine.clearAudio();
            for (int i = 0; i < 512; ++i)
                L[static_cast<std::size_t>(i)] = R[static_cast<std::size_t>(i)] = (i < 16) ? 1.0f : 0.0f;
            engine.process(p, {128.0, 0.0, false}, L.data(), R.data(), 512);
            for (int i = 0; i < 512; ++i) {
                REQUIRE(std::isfinite(L[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(R[static_cast<std::size_t>(i)]));
                REQUIRE(std::fabs(L[static_cast<std::size_t>(i)]) < 64.0f);
            }
        }
    }
}

TEST_CASE("Sync CPU engine maintains deterministic speed bound at 32^2 reference grid", "[engine][timing]") {
    wk::Engine engine;
    engine.prepare(48000.0, 256, 32);
    engine.setExecutionMode(wk::ExecutionMode::syncCpu);
    wk::Params p = wk::Params::defaults();
    std::vector<float> L(256, 0.1f), R(256, 0.1f);
    const double t0 = hba::core::test::threadSeconds();
    for (int b = 0; b < 8; ++b)
        engine.process(p, {128.0, 0.0, false}, L.data(), R.data(), 256);
    const double elapsed = hba::core::test::threadSeconds() - t0;
    CHECK(elapsed < 2.0);
}

TEST_CASE("MIDI notes do not inject mallet strikes at default 0% MIDI Strike, while UI Strike still sounds",
          "[engine][midi]") {
    wk::Engine engine;
    engine.prepare(48000.0, 256, 32);
    engine.setExecutionMode(wk::ExecutionMode::syncCpu);

    wk::Params p = wk::Params::defaults();
    p[wk::ParamId::mix] = 1.0f;
    p[wk::ParamId::orbitMode] = 0.0f;
    p[wk::ParamId::bow] = 0.0f;
    p[wk::ParamId::machWake] = 0.0f;
    REQUIRE(p[wk::ParamId::strikeGain] == 0.0f);

    engine.noteOn(60, 1.0f);
    std::vector<float> L(2048, 0.0f), R(2048, 0.0f);
    for (int off = 0; off < 2048; off += 256)
        engine.process(p, {128.0, 0.0, false}, L.data() + off, R.data() + off, 256);
    CHECK(rms(L, 1024) < 1.0e-6);

    engine.triggerStrike(1.6f);
    std::fill(L.begin(), L.end(), 0.0f);
    std::fill(R.begin(), R.end(), 0.0f);
    for (int off = 0; off < 2048; off += 256)
        engine.process(p, {128.0, 0.0, false}, L.data() + off, R.data() + off, 256);
    CHECK(rms(L, 1024) > 1.0e-3);

    engine.clearAudio();
    p[wk::ParamId::strikeGain] = 0.75f;
    engine.noteOn(60, 1.0f);
    std::fill(L.begin(), L.end(), 0.0f);
    std::fill(R.begin(), R.end(), 0.0f);
    for (int off = 0; off < 2048; off += 256)
        engine.process(p, {128.0, 0.0, false}, L.data() + off, R.data() + off, 256);
    CHECK(rms(L, 1024) > 1.0e-3);
}

TEST_CASE("Matrix routes to Input, Output, and envelope follower parameters modulate the audio path",
          "[engine][modulation]") {
    auto render = [](wk::Params p, const wk::ModRoutes& routes, float* envOut = nullptr) {
        wk::Engine engine;
        engine.prepare(48000.0, 256, 32);
        engine.setExecutionMode(wk::ExecutionMode::syncCpu);
        engine.setRoutes(routes);
        std::vector<float> L(2048, 0.0f), R(2048, 0.0f);
        for (int i = 0; i < 64; ++i)
            L[static_cast<std::size_t>(i)] = R[static_cast<std::size_t>(i)] = 0.15f;
        for (int off = 0; off < 2048; off += 256)
            engine.process(p, {128.0, 0.0, false}, L.data() + off, R.data() + off, 256);
        if (envOut != nullptr)
            *envOut = engine.telemetry().envLevel;
        return rms(L, 768);
    };

    wk::Params base = wk::Params::defaults();
    base[wk::ParamId::mix] = 1.0f;
    base[wk::ParamId::limit] = 0.0f;
    base[wk::ParamId::orbitMode] = 0.0f;
    base[wk::ParamId::bow] = 0.0f;
    base[wk::ParamId::machWake] = 0.0f;
    base[wk::ParamId::crash] = 0.0f;
    base[wk::ParamId::inputGain] = 0.0f;
    base[wk::ParamId::outputGain] = 0.0f;
    base[wk::ParamId::macro1] = 1.0f;

    const wk::ModRoutes empty{};
    const double dryRms = render(base, empty);
    REQUIRE(dryRms > 1.0e-4);

    {
        wk::ModRoutes routes{};
        routes[0] = wk::makeRoute(wk::ModSource::macro1, wk::ParamId::inputGain, 1.0f);
        wk::Params direct = base;
        direct[wk::ParamId::inputGain] = 12.0f;
        const double routedRms = render(base, routes);
        const double directRms = render(direct, empty);
        CHECK(routedRms > dryRms * 1.8);
        CHECK(routedRms == Catch::Approx(directRms).epsilon(1.0e-5));
    }
    {
        wk::ModRoutes routes{};
        routes[0] = wk::makeRoute(wk::ModSource::macro1, wk::ParamId::outputGain, 1.0f);
        wk::Params direct = base;
        direct[wk::ParamId::outputGain] = 12.0f;
        const double routedRms = render(base, routes);
        const double directRms = render(direct, empty);
        CHECK(routedRms > dryRms * 3.5);
        CHECK(routedRms == Catch::Approx(directRms).epsilon(1.0e-5));
    }
    {
        wk::Params envBase = base;
        envBase[wk::ParamId::envSens] = -12.0f;
        envBase[wk::ParamId::envAttack] = 2.0f;
        envBase[wk::ParamId::envRelease] = 200.0f;
        float envPlain = 0.0f, envMod = 0.0f;
        wk::ModRoutes routes{};
        routes[0] = wk::makeRoute(wk::ModSource::macro1, wk::ParamId::envSens, 1.0f);
        (void)render(envBase, empty, &envPlain);
        (void)render(envBase, routes, &envMod);
        CHECK(envMod > envPlain * 2.0f);
    }
}
