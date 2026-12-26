// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pf/engine.h"

#include <hba/core/test/click.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <numbers>
#include <tuple>
#include <vector>

namespace {
constexpr double kTwoPi = 6.28318530717958647692;

std::uint32_t nextRand(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s;
}

float randFloat(std::uint32_t& s) { return static_cast<float>(nextRand(s) >> 8) * (1.0f / 16777216.0f); }

// The default routes with every Motion modulator route replaced by `mods` (and the expression routes kept).
pf::ModRoutes routesWith(std::initializer_list<pf::ModRoute> mods) {
    pf::ModRoutes routes{};
    int slot = 0;
    for (const auto& route : mods)
        routes[static_cast<std::size_t>(slot++)] = route;
    for (const auto& route : pf::defaultRoutes())
        if (route.active() && (route.source < pf::ModSource::mod1 || route.source > pf::ModSource::mod4) &&
            route.source < pf::ModSource::macro1)
            routes[static_cast<std::size_t>(slot++)] = route;
    return routes;
}

float played(const pf::Engine& eng, pf::ParamId id) { return eng.telemetry().played[static_cast<std::size_t>(id)]; }
} // namespace

TEST_CASE("Changing the cube or replacing and clearing a playing imprint refreshes the corners", "[engine]") {
    pf::Engine e;
    e.prepare(48000.0, 4);
    e.setRoutes({});
    auto p = pf::Params::defaults();
    p[pf::ParamId::morphX] = 0.0f;
    p[pf::ParamId::morphY] = 0.0f;
    p[pf::ParamId::morphZ] = 0.0f;
    const auto play = [&](int cube) {
        p[pf::ParamId::cube] = static_cast<float>(cube);
        std::array<float, 512> l{}, r{};
        l[0] = r[0] = 0.25f;
        e.reset();
        e.process(p, {}, l.data(), r.data(), static_cast<int>(l.size()));
        return l;
    };
    constexpr int custom = pf::kNumCubes - 1;
    const auto original = play(custom);
    const auto a = play(0);
    const auto b = play(1);
    REQUIRE(a != b);
    CHECK(play(custom) == original);
    pf::ImprintData imprint;
    imprint.setSlot(0, pf::cubeAt(0).corners[0]);
    e.setImprint(imprint);
    CHECK(play(custom) == a);
    imprint.setSlot(0, pf::cubeAt(1).corners[0]);
    e.setImprint(imprint);
    CHECK(play(custom) == b);
    e.setImprint({});
    CHECK(play(custom) == original);
}

TEST_CASE("Block-size independence across regular and irregular host buffers", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 12000;

    auto params = pf::Params::defaults();
    params[pf::ParamId::motion] = 0.85f;
    params[pf::ParamId::drive] = 0.55f;
    params[pf::ParamId::spread] = 0.4f;

    std::vector<float> srcL(total), srcR(total);
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / fs;
        srcL[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::sin(kTwoPi * 55.0 * t)
            + 0.35 * std::sin(kTwoPi * 330.0 * t) + 0.2 * std::sin(kTwoPi * 1140.0 * t));
        srcR[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::sin(kTwoPi * 55.0 * t)
            + 0.35 * std::sin(kTwoPi * 332.0 * t) + 0.2 * std::sin(kTwoPi * 1135.0 * t));
    }

    // Blocks taken in turn from `sizes`.
    auto renderWithBlocks = [&](const std::vector<int>& sizes) {
        pf::Engine eng;
        eng.prepare(fs, 4);
        std::vector<float> outL = srcL, outR = srcR;
        const double qps = 172.0 / 60.0 / fs;
        std::size_t next = 0;
        for (int pos = 0; pos < total;) {
            const int n = std::min(sizes[next], total - pos);
            next = (next + 1) % sizes.size();
            pf::Transport tr { 172.0, pos * qps, true };
            eng.process(params, tr, outL.data() + pos, outR.data() + pos, n);
            pos += n;
        }
        return std::pair { outL, outR };
    };

    // From one sample to the whole render in one block, and a host's sizes changing from block to block: the engine
    // runs sample by sample and keeps nothing sized by a block, so every cut of the same audio plays it the same.
    const auto [refL, refR] = renderWithBlocks({512});
    for (const auto& sizes :
         std::vector<std::vector<int>>{{1}, {7}, {64}, {257}, {8192}, {total}, {3, 4096, 1, 700, 2, 64, 1500}}) {
        const auto [curL, curR] = renderWithBlocks(sizes);
        int differs = -1;
        for (int i = 0; i < total && differs < 0; ++i)
            if (curL[static_cast<std::size_t>(i)] != refL[static_cast<std::size_t>(i)] ||
                curR[static_cast<std::size_t>(i)] != refR[static_cast<std::size_t>(i)])
                differs = i;
        CAPTURE(sizes, differs);
        CHECK(differs == -1);
    }
}

TEST_CASE("BIBO stability under extreme audio-rate X/Y/Z sweeps and full resonance", "[engine]") {
    constexpr double fs = 48000.0;
    pf::Engine eng;
    eng.prepare(fs, 4);

    std::uint32_t seed = 0x1337c0deu;
    std::array<float, 128> bufL {}, bufR {};
    auto params = pf::Params::defaults();
    params[pf::ParamId::res] = 1.0f;
    params[pf::ParamId::drive] = 1.0f;
    params[pf::ParamId::motion] = 1.0f;
    params[pf::ParamId::limit] = 1.0f;
    params[pf::ParamId::ceiling] = -0.3f;

    float maxAbs = 0.0f;
    for (int block = 0; block < 400; ++block) {
        params[pf::ParamId::morphX] = randFloat(seed);
        params[pf::ParamId::morphY] = randFloat(seed);
        params[pf::ParamId::morphZ] = randFloat(seed);
        params[pf::ParamId::freq] = (randFloat(seed) * 2.0f - 1.0f) * 36.0f;
        params[pf::ParamId::transform] = randFloat(seed) * 2.0f - 1.0f;
        params[pf::ParamId::cube] = static_cast<float>(block % pf::kNumCubes);
        params[pf::ParamId::topology] = static_cast<float>(block % 3);
        params[pf::ParamId::drivePos] = static_cast<float>((block / 3) % 3);
        params[pf::ParamId::foldType] =
            static_cast<float>((block / 9) % static_cast<int>(pf::choices::foldType.size()));

        for (int i = 0; i < 128; ++i) {
            bufL[static_cast<std::size_t>(i)] = randFloat(seed) * 2.0f - 1.0f;
            bufR[static_cast<std::size_t>(i)] = randFloat(seed) * 2.0f - 1.0f;
        }
        pf::Transport tr { 174.0, block * 0.1, true };
        eng.process(params, tr, bufL.data(), bufR.data(), 128);
        for (int i = 0; i < 128; ++i) {
            const float l = bufL[static_cast<std::size_t>(i)];
            const float r = bufR[static_cast<std::size_t>(i)];
            REQUIRE(std::isfinite(l));
            REQUIRE(std::isfinite(r));
            maxAbs = std::max(maxAbs, std::max(std::abs(l), std::abs(r)));
        }
    }
    REQUIRE(maxAbs <= 1.01f);
}

TEST_CASE("Sub Lock preserves mono low end while Stereo Spread widens mids", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 8192;

    pf::Engine eng;
    eng.prepare(fs, 4);

    auto params = pf::Params::defaults();
    params[pf::ParamId::subLock] = 1.0f;
    params[pf::ParamId::subSplit] = 140.0f;
    params[pf::ParamId::spread] = 1.0f;
    params[pf::ParamId::drive] = 0.7f;
    params[pf::ParamId::motion] = 0.0f;
    params[pf::ParamId::limit] = 0.0f;

    // Feed a stereo-offset 45 Hz sub tone (well below 140 Hz split):
    // Sub Lock should collapse low energy strictly to mono.
    std::vector<float> bufL(total), bufR(total);
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / fs;
        bufL[static_cast<std::size_t>(i)] = static_cast<float>(0.5 * std::sin(kTwoPi * 45.0 * t));
        bufR[static_cast<std::size_t>(i)] = static_cast<float>(0.3 * std::sin(kTwoPi * 45.0 * t + 0.4));
    }

    for (int pos = 0; pos < total; pos += 256) {
        pf::Transport tr { 172.0, 0.0, true };
        eng.process(params, tr, bufL.data() + pos, bufR.data() + pos, 256);
    }

    double midEnergy = 0.0, sideEnergy = 0.0;
    for (int i = total / 2; i < total; ++i) {
        const double l = bufL[static_cast<std::size_t>(i)];
        const double r = bufR[static_cast<std::size_t>(i)];
        const double m = 0.5 * (l + r);
        const double s = 0.5 * (l - r);
        midEnergy += m * m;
        sideEnergy += s * s;
    }
    const double sideRelDb = 10.0 * std::log10(std::max(sideEnergy, 1e-18) / std::max(midEnergy, 1e-18));
    REQUIRE(midEnergy > 10.0);
    REQUIRE(sideRelDb < -55.0);
}

TEST_CASE("Modulating Drive with maximum Asym on silence emits no CV thump", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 4096;

    for (int f = 0; f < static_cast<int>(pf::choices::foldType.size()); ++f) {
        pf::Engine eng;
        eng.prepare(fs, 4);

        auto params = pf::Params::defaults();
        params[pf::ParamId::foldType] = static_cast<float>(f);
        params[pf::ParamId::drivePos] = static_cast<float>(pf::DrivePos::inter);
        params[pf::ParamId::drive] = 0.5f;
        params[pf::ParamId::asym] = 1.0f;
        params[pf::ParamId::motion] = 1.0f;
        params[pf::ParamId::mod1On] = 1.0f;
        params[pf::ParamId::mod1Rate] = 9.0f; // 1/16 fast sweep
        params[pf::ParamId::mod1Depth] = 1.0f;
        params[pf::ParamId::limit] = 0.0f;
        eng.setRoutes(routesWith({pf::makeRoute(pf::ModSource::mod1, pf::ParamId::drive, 1.0f)}));

        std::vector<float> bufL(total, 0.0f), bufR(total, 0.0f);
        const double qps = 172.0 / 60.0 / fs;
        for (int pos = 0; pos < total; pos += 128) {
            pf::Transport tr { 172.0, pos * qps, true };
            eng.process(params, tr, bufL.data() + pos, bufR.data() + pos, 128);
        }

        double maxAbs = 0.0;
        for (int i = 0; i < total; ++i)
            maxAbs = std::max(maxAbs, std::max<double>(std::abs(bufL[static_cast<std::size_t>(i)]),
                                                       std::abs(bufR[static_cast<std::size_t>(i)])));
        INFO("foldType=" << pf::choices::foldType[static_cast<std::size_t>(f)] << " peak=" << maxAbs);
        REQUIRE(maxAbs < 1.0e-4);
    }
}

TEST_CASE("Drive crossing 5% never steps the level: the serial cascade's stage limiting comes in from nothing",
          "[engine]") {
    // A saw with a partial on every resonance, Res full, Serial: the output's level once it has settled.
    const auto levelDb = [](float drive, float inputDb) {
        pf::Engine eng;
        eng.prepare(48000.0, 4);
        eng.setRoutes(pf::ModRoutes{});
        auto params = pf::Params::defaults();
        params[pf::ParamId::drive] = drive;
        params[pf::ParamId::res] = 1.0f;
        params[pf::ParamId::topology] = static_cast<float>(pf::Topology::serial);
        params[pf::ParamId::inputGain] = inputDb;
        params[pf::ParamId::motion] = 0.0f;
        params[pf::ParamId::limit] = 0.0f;
        params[pf::ParamId::subLock] = 0.0f;
        std::vector<float> left(256), right(256);
        double phase = 0.0, power = 0.0;
        constexpr int kBlocks = 400, kSettled = 200;
        for (int block = 0; block < kBlocks; ++block) {
            for (std::size_t i = 0; i < left.size(); ++i) {
                phase += 110.0 / 48000.0;
                phase -= std::floor(phase);
                left[i] = right[i] = static_cast<float>(0.5 * (2.0 * phase - 1.0));
            }
            eng.process(params, pf::Transport{120.0, 0.0, false}, left.data(), right.data(), 256);
            if (block >= kSettled)
                for (const float v : left)
                    power += static_cast<double>(v) * static_cast<double>(v);
        }
        return 10.0 * std::log10(power / static_cast<double>((kBlocks - kSettled) * 256));
    };
    for (const float inputDb : {0.0f, 12.0f}) {
        CAPTURE(inputDb);
        // Once 1.0 dB, and 4.5 dB with the input 12 dB up: the limiting switched on at 5%.
        CHECK(std::abs(levelDb(0.0501f, inputDb) - levelDb(0.0499f, inputDb)) < 0.05);
        CHECK(std::abs(levelDb(0.0005f, inputDb) - levelDb(0.0f, inputDb)) < 0.05);
        // However small Drive is, the limiting's ceiling stays finite: an infinite one would play NaN.
        CHECK(std::abs(levelDb(std::numeric_limits<float>::min(), inputDb) - levelDb(0.0f, inputDb)) < 0.05);
        // And it does limit: by 5% the hot resonances are held.
        CHECK(levelDb(0.05f, inputDb) < levelDb(0.0f, inputDb) - 0.5);
    }
}

TEST_CASE("Live Shaper switching across all 11 ADAA2 models is click-free", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int block = 256;

    pf::Engine eng;
    eng.prepare(fs, 4);

    auto params = pf::Params::defaults();
    params[pf::ParamId::drive] = 0.8f;
    params[pf::ParamId::asym] = 0.35f;
    params[pf::ParamId::drivePos] = static_cast<float>(pf::DrivePos::post);
    params[pf::ParamId::motion] = 0.0f;
    params[pf::ParamId::limit] = 0.0f;

    float prevL = 0.0f;
    float maxBoundaryJump = 0.0f;
    int samplePos = 0;
    for (int f = 0; f < static_cast<int>(pf::choices::foldType.size()); ++f) {
        params[pf::ParamId::foldType] = static_cast<float>(f);
        for (int b = 0; b < 4; ++b) {
            std::array<float, block> bufL {}, bufR {};
            for (int i = 0; i < block; ++i) {
                const double t = static_cast<double>(samplePos++) / fs;
                const float s = static_cast<float>(0.45 * std::sin(kTwoPi * 110.0 * t));
                bufL[static_cast<std::size_t>(i)] = s;
                bufR[static_cast<std::size_t>(i)] = s;
            }
            pf::Transport tr { 172.0, 0.0, true };
            eng.process(params, tr, bufL.data(), bufR.data(), block);
            if (f > 0 && b == 0) maxBoundaryJump = std::max(maxBoundaryJump, std::abs(bufL[0] - prevL));
            prevL = bufL[block - 1];
        }
    }
    REQUIRE(maxBoundaryJump < 0.12f);
}

TEST_CASE("MIDI expression (CC1, CC74, aftertouch) modulates X/Y/Z and Drive smoothly and is bit-identical when idle",
          "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 4096;

    auto params = pf::Params::defaults();
    params[pf::ParamId::motion] = 0.0f;
    params[pf::ParamId::morphX] = 0.45f;
    params[pf::ParamId::morphY] = 0.30f;
    params[pf::ParamId::morphZ] = 0.25f;
    params[pf::ParamId::drive] = 0.30f;

    std::vector<float> srcL(total), srcR(total);
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / fs;
        const float s = static_cast<float>(0.35 * std::sin(kTwoPi * 110.0 * t) + 0.25 * std::sin(kTwoPi * 520.0 * t));
        srcL[static_cast<std::size_t>(i)] = s;
        srcR[static_cast<std::size_t>(i)] = s;
    }

    auto renderWith = [&](auto configure) {
        pf::Engine eng;
        eng.prepare(fs, 4);
        configure(eng);
        std::vector<float> outL = srcL, outR = srcR;
        for (int pos = 0; pos < total; pos += 256) {
            pf::Transport tr{172.0, 0.0, false};
            eng.process(params, tr, outL.data() + pos, outR.data() + pos, 256);
        }
        return std::tuple{outL, outR, eng.telemetry()};
    };

    const auto [idleL, idleR, idleState] = renderWith([](pf::Engine&) {});
    const auto [neutL, neutR, neutState] = renderWith([](pf::Engine& e) {
        e.setModWheel(0.0f);
        e.setTimbre(0.5f);
        e.setAftertouch(0.0f);
    });
    for (int i = 0; i < total; ++i) {
        REQUIRE(idleL[static_cast<std::size_t>(i)] == neutL[static_cast<std::size_t>(i)]);
        REQUIRE(idleR[static_cast<std::size_t>(i)] == neutR[static_cast<std::size_t>(i)]);
    }
    const auto at = [](const pf::TelemetrySnapshot& t, pf::ParamId id) {
        return t.played[static_cast<std::size_t>(id)];
    };
    CHECK(at(neutState, pf::ParamId::morphX) == Catch::Approx(at(idleState, pf::ParamId::morphX)));

    const auto [modL, modR, modState] = renderWith([](pf::Engine& e) {
        e.setTimbre(1.0f);     // +0.45 on Morph X
        e.setModWheel(1.0f);   // +0.45 on Morph Y
        e.setAftertouch(1.0f); // +0.40 on Morph Z + +0.25 Drive
    });
    // Through the default routes every preset carries: Slide -> Morph X, Wheel -> Morph Y, Pressure -> Morph Z and
    // Drive.
    CHECK(at(modState, pf::ParamId::morphX) == Catch::Approx(0.90f).margin(0.02f));
    CHECK(at(modState, pf::ParamId::morphY) == Catch::Approx(0.75f).margin(0.02f));
    CHECK(at(modState, pf::ParamId::morphZ) == Catch::Approx(0.65f).margin(0.02f));
    CHECK(at(modState, pf::ParamId::drive) == Catch::Approx(0.55f).margin(0.02f));

    double maxDiff = 0.0;
    for (int i = 0; i < total; ++i) {
        REQUIRE(std::isfinite(modL[static_cast<std::size_t>(i)]));
        REQUIRE(std::isfinite(modR[static_cast<std::size_t>(i)]));
        maxDiff = std::max(maxDiff, static_cast<double>(std::abs(modL[static_cast<std::size_t>(i)] -
                                                                 idleL[static_cast<std::size_t>(i)])));
    }
    CHECK(maxDiff > 1e-2);
}

TEST_CASE("Pitch bend moves Freq by the bent semitones through its route, whatever the Glide", "[engine]") {
    constexpr double fs = 48000.0;
    pf::Engine eng;
    eng.prepare(fs, 4);

    auto params = pf::Params::defaults();
    params[pf::ParamId::glide] = 700.0f; // slow note glide
    params[pf::ParamId::motion] = 0.0f;
    eng.pitchBend(12.0f);

    std::array<float, 256> l{}, r{};
    // 10 blocks = ~53 ms: the bend (no glide) reaches +12 st through Freq's 4 ms smoothing.
    for (int b = 0; b < 10; ++b) {
        l.fill(0.0f);
        r.fill(0.0f);
        eng.process(params, {172.0, 0.0, false}, l.data(), r.data(), 256);
    }
    CHECK(played(eng, pf::ParamId::freq) == Catch::Approx(12.0f).margin(0.05f));
}

TEST_CASE("Limit OFF decouples headroom from Ceiling while preserving +12 dBFS safety bound", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 4096;

    // 1) +4 dBFS dry signal with Limit OFF and Ceiling = -12 dB passes unclipped (> 1.45 linear).
    {
        pf::Engine eng;
        eng.prepare(fs, 4);
        auto params = pf::Params::defaults();
        params[pf::ParamId::limit] = 0.0f;
        params[pf::ParamId::ceiling] = -12.0f;
        params[pf::ParamId::mix] = 0.0f;

        std::vector<float> l(total), r(total);
        for (int i = 0; i < total; ++i) {
            const float s = static_cast<float>(1.585 * std::sin(kTwoPi * 440.0 * static_cast<double>(i) / fs));
            l[static_cast<std::size_t>(i)] = s;
            r[static_cast<std::size_t>(i)] = s;
        }
        for (int pos = 0; pos < total; pos += 256)
            eng.process(params, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, 256);

        float peak = 0.0f;
        for (int i = total / 2; i < total; ++i)
            peak = std::max(peak, std::abs(l[static_cast<std::size_t>(i)]));
        REQUIRE(peak > 1.45f);
        REQUIRE(peak < 1.70f);
    }

    // 2) Extreme +24 dB input + +24 dB output with Limit OFF stays safely capped under +12 dBFS (~4.05).
    {
        pf::Engine eng;
        eng.prepare(fs, 4);
        auto params = pf::Params::defaults();
        params[pf::ParamId::limit] = 0.0f;
        params[pf::ParamId::inputGain] = 24.0f;
        params[pf::ParamId::outputGain] = 24.0f;
        params[pf::ParamId::mix] = 0.0f;

        std::vector<float> l(total), r(total);
        for (int i = 0; i < total; ++i) {
            const float s = static_cast<float>(std::sin(kTwoPi * 440.0 * static_cast<double>(i) / fs));
            l[static_cast<std::size_t>(i)] = s;
            r[static_cast<std::size_t>(i)] = s;
        }
        for (int pos = 0; pos < total; pos += 256)
            eng.process(params, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, 256);

        float peak = 0.0f;
        for (int i = 0; i < total; ++i) {
            REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
            peak = std::max(peak, std::abs(l[static_cast<std::size_t>(i)]));
        }
        REQUIRE(peak <= 4.05f);
    }
}

TEST_CASE("Limit ON with low Ceiling (-12 dB) safety-clips fast overshoots near Ceiling", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int block = 256;
    pf::Engine eng;
    eng.prepare(fs, 4);

    auto params = pf::Params::defaults();
    params[pf::ParamId::limit] = 1.0f;
    params[pf::ParamId::ceiling] = -12.0f;
    params[pf::ParamId::inputGain] = 24.0f;
    params[pf::ParamId::outputGain] = 24.0f;
    params[pf::ParamId::mix] = 0.0f;

    // Settle smoothers on silence, then hit with a sudden full-scale step/impulse burst.
    std::array<float, block> l{}, r{};
    for (int b = 0; b < 8; ++b) {
        l.fill(0.0f);
        r.fill(0.0f);
        eng.process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
    }

    const double ceilLin = std::pow(10.0, -12.0 / 20.0);
    float peak = 0.0f;
    for (int b = 0; b < 4; ++b) {
        for (int i = 0; i < block; ++i) {
            const float s =
                (b == 0 && i == 0)
                    ? 1.0f
                    : static_cast<float>(std::sin(kTwoPi * 440.0 * static_cast<double>(b * block + i) / fs));
            l[static_cast<std::size_t>(i)] = s;
            r[static_cast<std::size_t>(i)] = s;
        }
        eng.process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
        for (int i = 0; i < block; ++i) {
            REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
            peak = std::max(
                peak, std::max(std::abs(l[static_cast<std::size_t>(i)]), std::abs(r[static_cast<std::size_t>(i)])));
        }
    }
    CHECK(peak > static_cast<float>(ceilLin * 0.8));
    CHECK(peak <= static_cast<float>(ceilLin * 1.025));
}

TEST_CASE("A half turn of Fit goes round the circle, never through its centre", "[engine]") {
    for (const float to : {90.0f, 170.0f, 180.0f}) {
        pf::Engine engine;
        engine.prepare(48000.0, 4);
        engine.setRoutes({});
        auto params = pf::Params::defaults();
        params[pf::ParamId::mix] = 1.0f;
        std::vector<float> left(48000), right(48000);
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = static_cast<float>(0.25 * std::sin(kTwoPi * 110.0 * static_cast<double>(i) / 48000.0));
            right[i] = static_cast<float>(0.25 * std::sin(kTwoPi * 146.83 * static_cast<double>(i) / 48000.0));
        }
        constexpr std::size_t kBlock = 64, kAway = 24000 / kBlock * kBlock, kBack = 36000 / kBlock * kBlock;
        for (std::size_t at = 0; at + kBlock <= left.size(); at += kBlock) {
            params[pf::ParamId::fit] = at >= kAway && at < kBack ? to : 0.0f;
            engine.process(params, {}, left.data() + at, right.data() + at, static_cast<int>(kBlock));
        }
        CAPTURE(to);
        CHECK(hba::core::test::peakAboveDb(left, 48000.0, 12000) < -55.0);
        CHECK(hba::core::test::peakAboveDb(right, 48000.0, 12000) < -55.0);
    }
}

TEST_CASE("Fit 355->5 deg wrap and live Cube/Topology/Stages/DrivePos/Routing switches are click-free", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int block = 256;

    pf::Engine eng;
    eng.prepare(fs, 4);

    auto params = pf::Params::defaults();
    params[pf::ParamId::motion] = 0.0f;
    params[pf::ParamId::limit] = 0.0f;
    params[pf::ParamId::subLock] = 1.0f;
    params[pf::ParamId::fit] = 355.0f;

    int samplePos = 0;
    float lastSample = 0.0f;
    bool hasLast = false;
    auto runBlock = [&](int blocks) {
        float maxStep = 0.0f;
        int maxIdx = -1;
        float prevAtMax = 0.0f, curAtMax = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            std::array<float, block> l{}, r{};
            for (int i = 0; i < block; ++i) {
                const double t = static_cast<double>(samplePos++) / fs;
                const float s =
                    static_cast<float>(0.35 * std::sin(kTwoPi * 60.0 * t) + 0.25 * std::sin(kTwoPi * 440.0 * t));
                l[static_cast<std::size_t>(i)] = s;
                r[static_cast<std::size_t>(i)] = s;
            }
            eng.process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
            for (int i = 0; i < block; ++i) {
                const float cur = l[static_cast<std::size_t>(i)];
                REQUIRE(std::isfinite(cur));
                if (hasLast) {
                    const float step = std::abs(cur - lastSample);
                    if (step > maxStep) {
                        maxStep = step;
                        maxIdx = b * block + i;
                        prevAtMax = lastSample;
                        curAtMax = cur;
                    }
                }
                lastSample = cur;
                hasLast = true;
            }
        }
        return std::tuple{maxStep, maxIdx, prevAtMax, curAtMax};
    };

    runBlock(6);                     // settle
    params[pf::ParamId::fit] = 5.0f; // wraps across 360->0 boundary
    {
        const auto [step, idx, p, c] = runBlock(4);
        INFO("Fit wrap: idx=" << idx << " prev=" << p << " cur=" << c);
        CHECK(step < 0.14f);
    }

    params[pf::ParamId::cube] = 5.0f; // Acid Ladder
    {
        const auto [step, idx, p, c] = runBlock(4);
        INFO("Cube switch: idx=" << idx << " prev=" << p << " cur=" << c);
        CHECK(step < 0.22f);
    }

    params[pf::ParamId::topology] = 2.0f; // Parallel
    {
        const auto [step, idx, p, c] = runBlock(4);
        INFO("Topology switch: idx=" << idx << " prev=" << p << " cur=" << c);
        CHECK(step < 0.22f);
    }

    params[pf::ParamId::stages] = 1.0f; // 8P
    {
        const auto [step, idx, p, c] = runBlock(4);
        INFO("Stages switch: idx=" << idx << " prev=" << p << " cur=" << c);
        CHECK(step < 0.22f);
    }

    params[pf::ParamId::drivePos] = 2.0f; // Post
    {
        const auto [step, idx, p, c] = runBlock(4);
        INFO("DrivePos switch: idx=" << idx << " prev=" << p << " cur=" << c);
        CHECK(step < 0.22f);
    }

    params[pf::ParamId::stereoMode] = 1.0f; // Mid
    {
        const auto [step, idx, p, c] = runBlock(4);
        INFO("Routing switch: idx=" << idx << " prev=" << p << " cur=" << c);
        CHECK(step < 0.22f);
    }
}

namespace {

struct ParamChange {
    int at; // the sample a block starts at
    pf::ParamId id;
    float value;
};
using Stereo = std::pair<std::vector<float>, std::vector<float>>;

// A 60 Hz and a 440 Hz sine, the right channel's turned against the left's so Mid and Side both carry them, through
// the lattice at Resonance 0.9 with the limiter off: smooth enough that a click is the output's largest step from one
// sample to the next (a saw's own edges, 0.6 a sample, would hide one). Played in blocks of `block`, cut where a
// change comes.
Stereo playChanges(pf::Params params, const std::vector<ParamChange>& changes, int block, int total) {
    params[pf::ParamId::res] = 0.9f;
    params[pf::ParamId::limit] = 0.0f;
    params[pf::ParamId::motion] = 0.0f;
    pf::Engine eng;
    eng.prepare(48000.0, 4);
    eng.setRoutes(pf::ModRoutes{});
    Stereo out{std::vector<float>(static_cast<std::size_t>(total)),
               std::vector<float>(static_cast<std::size_t>(total))};
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / 48000.0;
        const auto at = static_cast<std::size_t>(i);
        out.first[at] = static_cast<float>(0.35 * std::sin(kTwoPi * 60.0 * t) + 0.25 * std::sin(kTwoPi * 440.0 * t));
        out.second[at] =
            static_cast<float>(0.35 * std::sin(kTwoPi * 60.0 * t + 1.0) + 0.25 * std::sin(kTwoPi * 440.0 * t + 0.7));
    }
    std::size_t next = 0;
    for (int pos = 0; pos < total;) {
        for (; next < changes.size() && changes[next].at == pos; ++next)
            params[changes[next].id] = changes[next].value;
        const int end = std::min(next < changes.size() ? changes[next].at : total, pos + block);
        eng.process(params, pf::Transport{}, out.first.data() + pos, out.second.data() + pos, end - pos);
        pos = end;
    }
    return out;
}

double largestStep(const Stereo& x, int from) {
    double step = 0.0;
    for (std::size_t i = static_cast<std::size_t>(std::max(from, 1)); i < x.first.size(); ++i)
        for (const auto* channel : {&x.first, &x.second})
            step =
                std::max(step, std::abs(static_cast<double>((*channel)[i]) - static_cast<double>((*channel)[i - 1])));
    return step;
}

int firstDifference(const Stereo& a, const Stereo& b) {
    for (std::size_t i = 0; i < a.first.size(); ++i)
        if (a.first[i] != b.first[i] || a.second[i] != b.second[i])
            return static_cast<int>(i);
    return -1;
}

} // namespace

TEST_CASE("A second Topology, Drive At or Routing change inside the 10 ms crossfade waits for it and never clicks",
          "[engine]") {
    constexpr int kFirst = 12000;         // 250 ms settled
    constexpr int kFade = 480;            // 10 ms
    constexpr int kTotal = kFirst + 2400; // and 50 ms after the first change
    struct Case {
        const char* name;
        ParamChange first, second;
    };
    const auto choice = [](pf::ParamId id, auto value) { return ParamChange{0, id, static_cast<float>(value)}; };
    const std::array cases{
        Case{"Topology", choice(pf::ParamId::topology, pf::Topology::parallel),
             choice(pf::ParamId::topology, pf::Topology::hybrid)},
        Case{"Drive At", choice(pf::ParamId::drivePos, pf::DrivePos::post),
             choice(pf::ParamId::drivePos, pf::DrivePos::pre)},
        Case{"Routing", choice(pf::ParamId::stereoMode, pf::StereoMode::side),
             choice(pf::ParamId::stereoMode, pf::StereoMode::mid)},
        Case{"Topology, then Drive At", choice(pf::ParamId::topology, pf::Topology::parallel),
             choice(pf::ParamId::drivePos, pf::DrivePos::post)},
    };
    const auto defaults = pf::Params::defaults();
    const auto at = [](ParamChange change, int sample) {
        change.at = sample;
        return change;
    };
    for (const Case& c : cases) {
        CAPTURE(c.name);
        // Each change alone (the first from the defaults, the second from where the first leaves them), and the two
        // with the second just after the first crossfade ends: how far each steps the output, and when that second
        // change is heard.
        const Stereo first = playChanges(defaults, {at(c.first, kFirst)}, 256, kTotal);
        auto settled = defaults;
        settled[c.first.id] = c.first.value;
        const Stereo afterFade =
            playChanges(defaults, {at(c.first, kFirst), at(c.second, kFirst + kFade + 16)}, 256, kTotal);
        const double alone = std::max({largestStep(first, kFirst),
                                       largestStep(playChanges(settled, {at(c.second, kFirst)}, 256, kTotal), kFirst),
                                       largestStep(afterFade, kFirst)});
        const int heardAfterFade = firstDifference(afterFade, first);
        for (const int gap : {1, 8, 64, 256, 470}) {
            // Played in blocks of the gap, the two changes come in blocks one after the other.
            for (const int block : {gap, 100}) {
                const Stereo both =
                    playChanges(defaults, {at(c.first, kFirst), at(c.second, kFirst + gap)}, block, kTotal);
                const double step = largestStep(both, kFirst);
                CAPTURE(gap, block, step, alone);
                INFO("a second change " << gap << " samples into the first's crossfade steps the output by " << step
                                        << " against " << alone
                                        << " for the changes apart: the lattice fading out must sound until the "
                                           "crossfade ends, and only then fade out what played");
                CHECK(step <= 1.05 * alone);
                const int heard = firstDifference(both, first);
                INFO("the second change is heard at sample " << heard << ", and at " << heardAfterFade
                                                             << " when it comes 16 samples after the first crossfade "
                                                                "ends: it must play once that crossfade ends");
                CHECK(heard >= 0);
                CHECK(heard < heardAfterFade);
            }
        }
    }
}

TEST_CASE("Envelope Follower tracks main Input and Sidechain bus independently", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int block = 256;

    auto params = pf::Params::defaults();
    params[pf::ParamId::motion] = 1.0f;
    params[pf::ParamId::morphX] = 0.2f;
    params[pf::ParamId::envAttack] = 4.6f;
    params[pf::ParamId::envRelease] = 138.0f;
    params[pf::ParamId::envSens] = 6.0f;
    params[pf::ParamId::mod1On] = 0.0f;
    params[pf::ParamId::mod2On] = 0.0f;
    const auto routes = routesWith({pf::makeRoute(pf::ModSource::env, pf::ParamId::morphX, 0.8f)});

    // Input mode responds to main signal
    {
        pf::Engine eng;
        eng.prepare(fs, 4);
        eng.setRoutes(routes);
        params[pf::ParamId::envSource] = static_cast<float>(pf::EnvSource::input);
        std::array<float, block> l{}, r{};
        for (int b = 0; b < 12; ++b) {
            for (int i = 0; i < block; ++i) {
                const float s =
                    static_cast<float>(0.6 * std::sin(kTwoPi * 220.0 * static_cast<double>(b * block + i) / fs));
                l[static_cast<std::size_t>(i)] = s;
                r[static_cast<std::size_t>(i)] = s;
            }
            eng.process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
        }
        CHECK(eng.telemetry().envLevel > 0.55f);
        CHECK(played(eng, pf::ParamId::morphX) > 0.40f);
    }

    // Sidechain mode ignores loud main input when sidechain is silent, then rises when sidechain hits.
    {
        pf::Engine eng;
        eng.prepare(fs, 4);
        eng.setRoutes(routes);
        params[pf::ParamId::envSource] = static_cast<float>(pf::EnvSource::sidechain);
        std::array<float, block> l{}, r{}, scSilent{}, scLoud{};
        for (int b = 0; b < 10; ++b) {
            for (int i = 0; i < block; ++i) {
                const float s =
                    static_cast<float>(0.7 * std::sin(kTwoPi * 220.0 * static_cast<double>(b * block + i) / fs));
                l[static_cast<std::size_t>(i)] = s;
                r[static_cast<std::size_t>(i)] = s;
            }
            eng.process(params, {172.0, 0.0, false}, l.data(), r.data(), block, scSilent.data(), scSilent.data());
        }
        CHECK(eng.telemetry().envLevel < 0.02f);

        for (int b = 0; b < 12; ++b) {
            for (int i = 0; i < block; ++i) {
                const float s =
                    static_cast<float>(0.7 * std::sin(kTwoPi * 220.0 * static_cast<double>(b * block + i) / fs));
                l[static_cast<std::size_t>(i)] = s;
                r[static_cast<std::size_t>(i)] = s;
                scLoud[static_cast<std::size_t>(i)] = s;
            }
            eng.process(params, {172.0, 0.0, false}, l.data(), r.data(), block, scLoud.data(), scLoud.data());
        }
        CHECK(eng.telemetry().envLevel > 0.55f);
    }
}

TEST_CASE("The follower rises and falls as the Follow page draws it: 90% of the way at Attack and at Release",
          "[engine][truth]") {
    // A step on the sidechain, up then down: the Env level against followerProgress, the curve the page draws, at
    // every block across the page's two seconds. Within 1% of the step.
    constexpr double fs = 48000.0;
    constexpr int block = 64;
    auto params = pf::Params::defaults();
    params[pf::ParamId::envSource] = static_cast<float>(pf::EnvSource::sidechain);
    params[pf::ParamId::envSens] = 0.0f;
    params[pf::ParamId::envAttack] = 40.0f;
    params[pf::ParamId::envRelease] = 500.0f;
    pf::Engine eng;
    eng.prepare(fs, 4);
    eng.setRoutes(pf::ModRoutes{});
    std::array<float, block> l{}, r{}, sc{};
    const auto run = [&](float level) {
        sc.fill(level);
        l.fill(0.0f);
        r.fill(0.0f);
        eng.process(params, {120.0, 0.0, false}, l.data(), r.data(), block, sc.data(), sc.data());
        return static_cast<double>(eng.telemetry().envLevel);
    };
    for (int b = 0; b < 50; ++b)
        run(0.0f);
    constexpr double step = 0.5 / (1.0 + 0.5 * 0.65); // the detector's soft knee at 0.5
    for (int b = 1; b <= static_cast<int>(2.0 * fs) / block; ++b) {
        const double t = static_cast<double>(b * block) / fs;
        const double env = run(0.5f);
        CAPTURE(t, env);
        CHECK(env / step == Catch::Approx(pf::followerProgress(t, 0.040)).margin(0.01));
    }
    for (int b = 1; b <= static_cast<int>(2.0 * fs) / block; ++b) {
        const double t = static_cast<double>(b * block) / fs;
        const double env = run(0.0f);
        CAPTURE(t, env);
        CHECK(env / step == Catch::Approx(1.0 - pf::followerProgress(t, 0.500)).margin(0.01));
    }
}

TEST_CASE("Switching Drive At, Topology or Routing stays within 1 dB of the louder of its two settings", "[engine]") {
    constexpr int kSwitch = 7200, kTotal = kSwitch + 1200;
    // A tone, and a kick with a hat over a low tone, each side its own.
    const auto input = [](bool drums) {
        Stereo in{std::vector<float>(kTotal), std::vector<float>(kTotal)};
        std::uint32_t seed = 7;
        const auto noise = [&seed] {
            seed = seed * 1664525u + 1013904223u;
            return static_cast<double>(seed) / 2147483648.0 - 1.0;
        };
        for (int i = 0; i < kTotal; ++i) {
            const double t = i / 48000.0, hit = std::fmod(t, 0.14);
            const auto side = [&](double phase) {
                if (!drums)
                    return 0.25 * std::sin(kTwoPi * 1000.0 * t + phase);
                return 0.4 * std::exp(-18.0 * hit) *
                           std::sin(kTwoPi * (50.0 * hit + 6.0 - 6.0 * std::exp(-30.0 * hit))) +
                       0.12 * std::exp(-40.0 * hit) * noise() + 0.06 * std::sin(kTwoPi * 110.0 * t + phase);
            };
            in.first[static_cast<std::size_t>(i)] = static_cast<float>(side(0.0));
            in.second[static_cast<std::size_t>(i)] = static_cast<float>(side(0.7));
        }
        return in;
    };
    for (const bool drums : {false, true}) {
        const Stereo in = input(drums);
        for (const pf::ParamId id : {pf::ParamId::drivePos, pf::ParamId::topology, pf::ParamId::stereoMode}) {
            // The loudest sample on each side once `to` has taken over from `from`.
            const auto peaks = [&](int from, int to) {
                auto p = pf::Params::defaults();
                p[pf::ParamId::limit] = 0.0f;
                p[pf::ParamId::motion] = 0.0f;
                p[id] = static_cast<float>(from);
                pf::Engine eng;
                eng.prepare(48000.0, 4);
                eng.setRoutes(pf::ModRoutes{});
                Stereo out = in;
                eng.process(p, {}, out.first.data(), out.second.data(), kSwitch);
                p[id] = static_cast<float>(to);
                eng.process(p, {}, out.first.data() + kSwitch, out.second.data() + kSwitch, kTotal - kSwitch);
                std::array<double, 2> peak{};
                for (auto i = static_cast<std::size_t>(kSwitch); i < out.first.size(); ++i) {
                    peak[0] = std::max(peak[0], static_cast<double>(std::abs(out.first[i])));
                    peak[1] = std::max(peak[1], static_cast<double>(std::abs(out.second[i])));
                }
                return peak;
            };
            const std::array held{peaks(0, 0), peaks(1, 1), peaks(2, 2)};
            for (int from = 0; from < 3; ++from)
                for (int to = 0; to < 3; ++to) {
                    if (from == to)
                        continue;
                    const auto switched = peaks(from, to);
                    for (std::size_t ch = 0; ch < 2; ++ch) {
                        const double louder =
                            std::max(held[static_cast<std::size_t>(from)][ch], held[static_cast<std::size_t>(to)][ch]);
                        const double overDb = 20.0 * std::log10(switched[ch] / louder);
                        CAPTURE(drums, pf::spec(id).key, from, to, ch);
                        CHECK(overDb < 1.0);
                    }
                }
        }
    }
}

TEST_CASE("A touch of Filter FM leaves the lowest Freq where it was, and deep FM there is stable", "[engine]") {
    constexpr double kRate = 192000.0;
    constexpr std::size_t kTotal = 57600;
    const auto play = [](int cube, float fm, double hz, double level) {
        pf::Engine eng;
        eng.prepare(kRate, 8);
        eng.setRoutes(pf::ModRoutes{});
        auto p = pf::Params::defaults();
        for (const auto id : {pf::ParamId::limit, pf::ParamId::motion, pf::ParamId::subLock, pf::ParamId::drive})
            p[id] = 0.0f;
        p[pf::ParamId::cube] = static_cast<float>(cube);
        p[pf::ParamId::freq] = pf::spec(pf::ParamId::freq).min;
        p[pf::ParamId::fmAmount] = fm;
        std::vector<float> l(kTotal);
        for (std::size_t i = 0; i < kTotal; ++i)
            l[i] = static_cast<float>(level * std::sin(kTwoPi * hz * static_cast<double>(i) / kRate));
        std::vector<float> r = l;
        eng.process(p, {}, l.data(), r.data(), static_cast<int>(kTotal));
        return l;
    };
    for (int cube = 0; cube < 8; ++cube) {
        CAPTURE(cube);
        const auto levelDb = [&](float fm) {
            double sum = 0.0;
            const auto out = play(cube, fm, 40.0, 0.05);
            for (std::size_t i = kTotal / 2; i < kTotal; ++i)
                sum += static_cast<double>(out[i]) * static_cast<double>(out[i]);
            return 10.0 * std::log10(sum);
        };
        CHECK(std::abs(levelDb(0.0005f) - levelDb(0.0f)) < 0.1);
        float loudest = 0.0f;
        for (const float x : play(cube, 1.0f, 55.0, 1.0)) {
            REQUIRE(std::isfinite(x));
            loudest = std::max(loudest, std::abs(x));
        }
        CHECK(loudest < 8.0f);
    }
}

TEST_CASE("Audio-rate Filter FM (Input, Sidechain, Pitch Sine) modulates cutoff stably", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 4096;

    auto renderFm = [&](float fmAmt, pf::FmSource src) {
        pf::Engine eng;
        eng.prepare(fs, 4);
        auto params = pf::Params::defaults();
        params[pf::ParamId::motion] = 0.0f;
        params[pf::ParamId::fmAmount] = fmAmt;
        params[pf::ParamId::fmSource] = static_cast<float>(src);
        params[pf::ParamId::limit] = 0.0f;
        std::vector<float> l(total), r(total), sc(total);
        for (int i = 0; i < total; ++i) {
            const double t = static_cast<double>(i) / fs;
            l[static_cast<std::size_t>(i)] = static_cast<float>(0.45 * std::sin(kTwoPi * 310.0 * t));
            r[static_cast<std::size_t>(i)] = l[static_cast<std::size_t>(i)];
            sc[static_cast<std::size_t>(i)] = static_cast<float>(0.7 * std::sin(kTwoPi * 110.0 * t));
        }
        for (int pos = 0; pos < total; pos += 256)
            eng.process(params, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, 256, sc.data() + pos,
                        sc.data() + pos);
        return l;
    };

    const auto base = renderFm(0.0f, pf::FmSource::input);
    for (auto src : {pf::FmSource::input, pf::FmSource::sidechain, pf::FmSource::pitchSine}) {
        const auto mod = renderFm(0.75f, src);
        double diffEnergy = 0.0;
        for (int i = total / 2; i < total; ++i) {
            REQUIRE(std::isfinite(mod[static_cast<std::size_t>(i)]));
            REQUIRE(std::abs(mod[static_cast<std::size_t>(i)]) < 3.5f);
            const double d = static_cast<double>(mod[static_cast<std::size_t>(i)] - base[static_cast<std::size_t>(i)]);
            diffEnergy += d * d;
        }
        CHECK(diffEnergy > 0.5);
    }
}

TEST_CASE("Mid and Side stereo routing cleanly isolate their respective components", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 4096;

    // Pure Side input (L = +s, R = -s) into Mid routing: Side passes uncolored, Mid stays ~0.
    {
        pf::Engine eng;
        eng.prepare(fs, 4);
        auto params = pf::Params::defaults();
        params[pf::ParamId::stereoMode] = static_cast<float>(pf::StereoMode::mid);
        params[pf::ParamId::subLock] = 0.0f;
        params[pf::ParamId::drive] = 0.8f;
        params[pf::ParamId::limit] = 0.0f;
        params[pf::ParamId::motion] = 0.0f;

        std::vector<float> l(total), r(total);
        for (int i = 0; i < total; ++i) {
            const float s = static_cast<float>(0.4 * std::sin(kTwoPi * 520.0 * static_cast<double>(i) / fs));
            l[static_cast<std::size_t>(i)] = s;
            r[static_cast<std::size_t>(i)] = -s;
        }
        for (int pos = 0; pos < total; pos += 256)
            eng.process(params, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, 256);

        double midEnergy = 0.0, sideEnergy = 0.0;
        for (int i = total / 2; i < total; ++i) {
            const double m = 0.5 * (l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)]);
            const double s = 0.5 * (l[static_cast<std::size_t>(i)] - r[static_cast<std::size_t>(i)]);
            midEnergy += m * m;
            sideEnergy += s * s;
        }
        CHECK(sideEnergy > 100.0);
        CHECK(midEnergy < 1e-6);
    }

    // Pure Mid input (L = +s, R = +s) into Side routing: Mid passes cleanly, Side stays ~0.
    {
        pf::Engine eng;
        eng.prepare(fs, 4);
        auto params = pf::Params::defaults();
        params[pf::ParamId::stereoMode] = static_cast<float>(pf::StereoMode::side);
        params[pf::ParamId::subLock] = 0.0f;
        params[pf::ParamId::drive] = 0.8f;
        params[pf::ParamId::limit] = 0.0f;
        params[pf::ParamId::motion] = 0.0f;

        std::vector<float> l(total), r(total);
        for (int i = 0; i < total; ++i) {
            const float s = static_cast<float>(0.4 * std::sin(kTwoPi * 520.0 * static_cast<double>(i) / fs));
            l[static_cast<std::size_t>(i)] = s;
            r[static_cast<std::size_t>(i)] = s;
        }
        for (int pos = 0; pos < total; pos += 256)
            eng.process(params, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, 256);

        double midEnergy = 0.0, sideEnergy = 0.0;
        for (int i = total / 2; i < total; ++i) {
            const double m = 0.5 * (l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)]);
            const double s = 0.5 * (l[static_cast<std::size_t>(i)] - r[static_cast<std::size_t>(i)]);
            midEnergy += m * m;
            sideEnergy += s * s;
        }
        CHECK(midEnergy > 100.0);
        CHECK(sideEnergy < 1e-6);
    }
}

TEST_CASE("PDC latency includes oversampling HIIR group delay, lattice delay, and limiter lookahead", "[engine]") {
    pf::Engine eng2, eng4, eng8;
    eng2.prepare(48000.0, 2);
    eng4.prepare(48000.0, 4);
    eng8.prepare(48000.0, 8);
    CHECK(eng2.oversamplingFactor() == 2);
    CHECK(eng4.oversamplingFactor() == 4);
    CHECK(eng8.oversamplingFactor() == 8);
    // HIIR round trip + 2 oversampled samples: 4.05 + 1.0, 5.45 + 0.5, 5.88 + 0.25 -> 5, 6, 6 samples.
    CHECK(eng4.latencySamples() == eng2.latencySamples() + 1);
    CHECK(eng8.latencySamples() == eng4.latencySamples());

    // Measured DC group delay (impulse centroid) of the dry path rounds to the reported latency.
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        for (int factor : {2, 4, 8}) {
            pf::Engine eng;
            eng.prepare(fs, factor);
            auto params = pf::Params::defaults();
            params[pf::ParamId::mix] = 0.0f;
            params[pf::ParamId::subLock] = 0.0f;
            params[pf::ParamId::limit] = 0.0f;
            params[pf::ParamId::motion] = 0.0f;
            constexpr int total = 8192;
            std::vector<float> l(total, 0.0f), r(total, 0.0f);
            l[0] = r[0] = 0.25f;
            for (int pos = 0; pos < total; pos += 256)
                eng.process(params, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, 256);
            double sum = 0.0, moment = 0.0;
            for (int i = 0; i < total; ++i) {
                sum += static_cast<double>(l[static_cast<std::size_t>(i)]);
                moment += static_cast<double>(i) * static_cast<double>(l[static_cast<std::size_t>(i)]);
            }
            const double groupDelay = moment / sum;
            CAPTURE(fs, factor, groupDelay, eng.latencySamples());
            CHECK(std::abs(groupDelay - static_cast<double>(eng.latencySamples())) < 0.2);
        }
    }
}

TEST_CASE("Free Hz modulators are BPM-independent, phase-locked across Follow and Ratio, retrigger on MIDI, and "
          "block-size exact",
          "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 4800; // 0.1 s

    auto makeFreeParams = [] {
        auto p = pf::Params::defaults();
        p[pf::ParamId::motion] = 0.85f;
        p[pf::ParamId::mod1On] = 1.0f;
        p[pf::ParamId::mod1Mode] = static_cast<float>(pf::ModMode::freeRun);
        p[pf::ParamId::mod1Hz] = 2.5f;
        p[pf::ParamId::mod1Phase] = 0.0f;
        p[pf::ParamId::mod2On] = 1.0f;
        p[pf::ParamId::mod2Follow] = 1.0f; // follows Mod 1
        p[pf::ParamId::mod2Ratio] = 4.0f;  // x2 -> 5.0 Hz
        p[pf::ParamId::mod2Mode] = static_cast<float>(pf::ModMode::sync);
        p[pf::ParamId::mod3On] = 0.0f;
        p[pf::ParamId::mod4On] = 0.0f;
        return p;
    };
    const auto routes = routesWith({pf::makeRoute(pf::ModSource::mod1, pf::ParamId::morphX, 0.7f),
                                    pf::makeRoute(pf::ModSource::mod2, pf::ParamId::morphY, 0.6f)});

    // 1) BPM independence and the linked phase ratio.
    {
        const auto params = makeFreeParams();
        std::vector<float> lSlow(total), rSlow(total), lFast(total), rFast(total);
        for (int i = 0; i < total; ++i) {
            const float s = static_cast<float>(0.35 * std::sin(kTwoPi * 110.0 * static_cast<double>(i) / fs));
            lSlow[static_cast<std::size_t>(i)] = lFast[static_cast<std::size_t>(i)] = s;
            rSlow[static_cast<std::size_t>(i)] = rFast[static_cast<std::size_t>(i)] = s;
        }
        pf::Engine engSlow, engFast;
        engSlow.prepare(fs, 4);
        engFast.prepare(fs, 4);
        engSlow.setRoutes(routes);
        engFast.setRoutes(routes);
        engSlow.process(params, {85.0, 1.25, true}, lSlow.data(), rSlow.data(), total);
        engFast.process(params, {178.0, 9.75, true}, lFast.data(), rFast.data(), total);

        double maxDiff = 0.0;
        for (int i = 0; i < total; ++i) {
            maxDiff = std::max(maxDiff, std::abs(static_cast<double>(lSlow[static_cast<std::size_t>(i)] -
                                                                     lFast[static_cast<std::size_t>(i)])));
            maxDiff = std::max(maxDiff, std::abs(static_cast<double>(rSlow[static_cast<std::size_t>(i)] -
                                                                     rFast[static_cast<std::size_t>(i)])));
        }
        CHECK(maxDiff == 0.0);

        // The block's last control tick reads the free clock at sample 4792 (ticks every 8 samples): Mod 1's phase
        // is frac(t * 2.5), Mod 2's (following at x2, with its own 90 degrees) frac(t * 5.0 + 90/360).
        const auto& t = engSlow.telemetry();
        const double tTick =
            static_cast<double>((total - 1) / pf::Engine::kControlInterval * pf::Engine::kControlInterval) / fs;
        CHECK(t.modClock[0] == Catch::Approx(tTick).margin(1e-9));
        CHECK(t.modPhase[0] == Catch::Approx(static_cast<float>(std::fmod(tTick * 2.5, 1.0))).margin(1e-5f));
        CHECK(t.modPhase[1] == Catch::Approx(static_cast<float>(std::fmod(tTick * 5.0 + 0.25, 1.0))).margin(1e-5f));
    }

    // 2) A MIDI note restarts Free R and Envelope modulators.
    {
        auto params = pf::Params::defaults();
        params[pf::ParamId::mod1On] = 1.0f;
        params[pf::ParamId::mod1Mode] = static_cast<float>(pf::ModMode::freeRetrig);
        params[pf::ParamId::mod1Hz] = 4.0f;
        params[pf::ParamId::mod1Phase] = 0.0f;
        params[pf::ParamId::mod2On] = 1.0f;
        params[pf::ParamId::mod2Mode] = static_cast<float>(pf::ModMode::oneShot);
        params[pf::ParamId::mod2Rate] = 9.0f; // 1/16 = 0.25 qn
        params[pf::ParamId::mod2Phase] = 0.0f;

        pf::Engine eng;
        eng.prepare(fs, 4);
        std::vector<float> l(4800, 0.1f), r(4800, 0.1f);
        eng.process(params, {120.0, 0.0, true}, l.data(), r.data(), 4800);
        CHECK(eng.telemetry().modClock[0] > 0.09);
        CHECK(eng.telemetry().modPhase[1] < 0.99999f);

        // Long enough for the envelope (0.25 qn = 0.125 s at 120 BPM) to reach its end and hold it.
        eng.process(params, {120.0, 0.2, true}, l.data(), r.data(), 4800);
        CHECK(eng.telemetry().modPhase[1] > 0.999f);

        // A note restarts the note clock: Free R and the envelope start again near 0.
        eng.noteOn(48);
        std::vector<float> tinyL(16, 0.1f), tinyR(16, 0.1f);
        eng.process(params, {120.0, 0.4, true}, tinyL.data(), tinyR.data(), 16);
        CHECK(eng.telemetry().modClock[0] == Catch::Approx(8.0 / fs).margin(1e-9));
        CHECK(eng.telemetry().modPhase[0] < 0.01f);
        CHECK(eng.telemetry().modPhase[1] < 0.01f);
    }

    // 3) Bit-exact block-size independence with Free and Free R modulators active.
    {
        auto params = makeFreeParams();
        params[pf::ParamId::mod3On] = 1.0f;
        params[pf::ParamId::mod3Mode] = static_cast<float>(pf::ModMode::freeRetrig);
        params[pf::ParamId::mod3Hz] = 3.2f;
        auto routes3 = routes;
        routes3[31] = pf::makeRoute(pf::ModSource::mod3, pf::ParamId::freq, 0.25f);

        auto renderChunked = [&](int chunkSize) {
            pf::Engine eng;
            eng.prepare(fs, 4);
            eng.setRoutes(routes3);
            std::vector<float> l(1024), r(1024);
            for (int i = 0; i < 1024; ++i) {
                l[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::sin(kTwoPi * 165.0 * i / fs));
                r[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::cos(kTwoPi * 165.0 * i / fs));
            }
            for (int pos = 0; pos < 1024; pos += chunkSize) {
                const int n = std::min(chunkSize, 1024 - pos);
                eng.process(params, {172.0, static_cast<double>(pos) * (172.0 / (60.0 * fs)), true}, l.data() + pos,
                            r.data() + pos, n);
            }
            return std::pair{l, r};
        };

        const auto [refL, refR] = renderChunked(512);
        for (int bs : {1, 7, 64, 257}) {
            const auto [curL, curR] = renderChunked(bs);
            for (std::size_t i = 0; i < refL.size(); ++i) {
                REQUIRE(curL[i] == refL[i]);
                REQUIRE(curR[i] == refR[i]);
            }
        }
    }
}

TEST_CASE("A tempo change leaves a held note's Retrig loop where it was and a finished Envelope finished", "[engine]") {
    using P = pf::ParamId;
    constexpr int block = 480; // 10 ms
    auto p = pf::Params::defaults();
    p[P::mod1On] = p[P::mod2On] = 1.0f;
    p[P::mod1Mode] = static_cast<float>(pf::ModMode::retrig);
    p[P::mod2Mode] = static_cast<float>(pf::ModMode::oneShot);
    p[P::mod2Rate] = 9.0f; // 1/16
    p[P::mod2Sustain] = 0.5f;
    const auto eng = std::make_unique<pf::Engine>();
    eng->prepare(48000.0, 2);
    pf::Transport host{140.0, 0.0, true};
    const auto run = [&](int blocks) {
        for (int b = 0; b < blocks; ++b) {
            std::array<float, block> l{}, r{};
            eng->process(p, host, l.data(), r.data(), block);
            host.ppq += host.bpm / 60.0 * block / 48000.0;
        }
    };
    const auto& t = eng->telemetry();
    const double lastTick = static_cast<double>(block - pf::Engine::kControlInterval) / 48000.0;

    run(37);
    eng->noteOn(60);
    run(400);
    host.bpm = 60.0;
    run(1);
    CHECK(t.modClock[0] == Catch::Approx(4.0 * 140.0 / 60.0 + lastTick).margin(1.0e-6));
    CHECK(t.modPhase[1] == Catch::Approx(0.5f));

    host.bpm = 140.0;
    eng->noteOff(60);
    run(100);
    REQUIRE(t.modPhase[1] == Catch::Approx(1.0f));
    for (const double bpm : {60.0, 200.0, 90.0}) {
        host.bpm = bpm;
        run(1);
        CHECK(t.modPhase[1] == Catch::Approx(1.0f));
    }
}

TEST_CASE("Key tracks the played note through its route, gliding 90% of the way in the Glide time", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int block = 48; // 1 ms
    auto eng = std::make_unique<pf::Engine>();
    eng->prepare(fs, 2);
    eng->setRoutes(routesWith({pf::makeRoute(pf::ModSource::key, pf::ParamId::freq, pf::kKeyFreqAmount)}));
    auto params = pf::Params::defaults();
    params[pf::ParamId::glide] = 100.0f;
    std::array<float, block> l{}, r{};
    eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
    CHECK(played(*eng, pf::ParamId::freq) == Catch::Approx(0.0f).margin(1e-6f)); // no note yet: F1
    eng->noteOn(53);                                                             // F3, 24 semitones above F1
    for (int ms = 0; ms < 100; ++ms)
        eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
    // 90% of 24 st after the Glide time, less Freq's 4 ms smoothing and the 8-sample control tick.
    CHECK(played(*eng, pf::ParamId::freq) == Catch::Approx(21.6f).margin(0.6f));
    for (int ms = 0; ms < 900; ++ms)
        eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
    CHECK(played(*eng, pf::ParamId::freq) == Catch::Approx(24.0f).margin(0.01f));
    CHECK(eng->telemetry().note == 53);
    // Let go: the note stays where it was played (the poles do not fall back to F1), and so on all-notes-off.
    eng->noteOff(53);
    eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
    CHECK(played(*eng, pf::ParamId::freq) == Catch::Approx(24.0f).margin(0.01f));
    eng->allNotesOff();
    for (int ms = 0; ms < 100; ++ms)
        eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
    CHECK(played(*eng, pf::ParamId::freq) == Catch::Approx(24.0f).margin(0.01f));
    // The whole keyboard: C8 (MIDI 108) is 79 st above F1, past Freq's set range.
    params[pf::ParamId::glide] = 0.0f;
    eng->noteOn(108);
    for (int ms = 0; ms < 50; ++ms)
        eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), block);
    CHECK(played(*eng, pf::ParamId::freq) == Catch::Approx(79.0f).margin(0.01f));
}

TEST_CASE("A macro moves what it is routed to, and the engine reports every played value", "[engine]") {
    auto eng = std::make_unique<pf::Engine>();
    eng->prepare(48000.0, 4);
    pf::ModRoutes routes{};
    routes[0] = pf::makeRoute(pf::ModSource::macro1, pf::ParamId::morphX, 0.8f);
    routes[1] = pf::makeRoute(pf::ModSource::macro1, pf::ParamId::outputGain, -0.1f);
    eng->setRoutes(routes);
    auto params = pf::Params::defaults();
    params[pf::ParamId::macro1] = 1.0f;
    std::array<float, 256> l{}, r{};
    for (int b = 0; b < 20; ++b)
        eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), 256);
    const auto& t = eng->telemetry();
    CHECK(t.played[static_cast<std::size_t>(pf::ParamId::morphX)] == Catch::Approx(0.76f).margin(1e-4f));
    CHECK(t.played[static_cast<std::size_t>(pf::ParamId::outputGain)] == Catch::Approx(-1.2f).margin(1e-3f));
    CHECK(t.source[static_cast<std::size_t>(pf::ModSource::macro1)] == 1.0f);
    CHECK(t.route[0] == Catch::Approx(0.8f));
    CHECK(t.played[static_cast<std::size_t>(pf::ParamId::cube)] == params[pf::ParamId::cube]);
    // Silence: not active once 300 ms have passed with nothing above -80 dBFS.
    CHECK_FALSE(t.active);
}

TEST_CASE("The engine reports every parameter it smooths as the smoothing plays it: gains in dB, Fit as an angle",
          "[engine]") {
    // A step on each, block by block: what remains of the step after n samples of the engine's 4 ms one-pole is
    // exp(-n / 4 ms). A gain steps as a gain and is reported in dB; Fit turns by the shorter arc and is reported
    // wrapped onto [0, 360).
    constexpr double fs = 48000.0;
    constexpr int block = 64;
    enum class As { value, gain, angle };
    struct Step {
        pf::ParamId id;
        float from, to;
        As as;
    };
    using P = pf::ParamId;
    for (const Step s : {Step{P::morphX, 0.0f, 1.0f, As::value}, Step{P::morphY, 1.0f, 0.0f, As::value},
                         Step{P::morphZ, 0.0f, 1.0f, As::value}, Step{P::freq, -24.0f, 24.0f, As::value},
                         Step{P::res, 0.2f, 0.9f, As::value}, Step{P::transform, -1.0f, 1.0f, As::value},
                         Step{P::drive, 0.0f, 1.0f, As::value}, Step{P::asym, 0.0f, 1.0f, As::value},
                         Step{P::spread, 0.0f, 1.0f, As::value}, Step{P::mix, 0.0f, 1.0f, As::value},
                         Step{P::subSplit, 40.0f, 250.0f, As::value}, Step{P::fmAmount, 0.0f, 1.0f, As::value},
                         Step{P::inputGain, -12.0f, 12.0f, As::gain}, Step{P::outputGain, -12.0f, 0.0f, As::gain},
                         Step{P::ceiling, -12.0f, 0.0f, As::gain}, Step{P::envSens, -12.0f, 24.0f, As::gain},
                         Step{P::fit, 350.0f, 20.0f, As::angle}, Step{P::fit, 300.0f, 0.0f, As::angle}}) {
        pf::Engine eng;
        eng.prepare(fs, 4);
        eng.setRoutes(pf::ModRoutes{});
        auto params = pf::Params::defaults();
        params[s.id] = s.from;
        std::array<float, block> l{}, r{};
        eng.process(params, {}, l.data(), r.data(), block);
        params[s.id] = s.to;
        const auto gain = [](double db) { return std::pow(10.0, db / 20.0); };
        // How far the reported value is from what the one-pole plays after n samples, in the parameter's unit.
        const auto miss = [&](float reported, int n) {
            const double remains = std::exp(-static_cast<double>(n) / (0.004 * fs));
            const auto toward = [remains](double from, double to) { return to + (from - to) * remains; };
            switch (s.as) {
            case As::gain:
                return std::log10(gain(reported) / toward(gain(s.from), gain(s.to))) * 20.0;
            case As::angle:
                return std::remainder(reported - toward(s.to + std::remainder(s.from - s.to, 360.0), s.to), 360.0);
            case As::value:
                break;
            }
            return reported - toward(s.from, s.to);
        };
        INFO("the editor draws what the engine reports: the smoothed value it plays, in the parameter's own unit and "
             "range, not the target it heads for");
        for (int b = 1; b <= 20; ++b) {
            eng.process(params, {}, l.data(), r.data(), block);
            const float reported = played(eng, s.id);
            CAPTURE(pf::spec(s.id).name, s.from, s.to, b, reported);
            CHECK(std::abs(miss(reported, b * block)) < 1.0e-4);
            CHECK(reported >= pf::spec(s.id).min);
            CHECK(reported < pf::spec(s.id).max + (s.as == As::angle ? 0.0f : 1.0e-4f));
        }
        for (int b = 0; b < 100; ++b)
            eng.process(params, {}, l.data(), r.data(), block);
        CAPTURE(pf::spec(s.id).name, s.from, s.to);
        CHECK(played(eng, s.id) == Catch::Approx(s.to).margin(1.0e-4));
    }
}

TEST_CASE("The engine is active while audio flows and for 300 ms after", "[engine]") {
    auto eng = std::make_unique<pf::Engine>();
    eng->prepare(48000.0, 4);
    auto params = pf::Params::defaults();
    std::array<float, 480> l{}, r{};
    l.fill(0.1f);
    r.fill(0.1f);
    eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), 480);
    CHECK(eng->telemetry().active);
    CHECK(eng->telemetry().inPeakL == Catch::Approx(0.1f));
    for (int b = 0; b < 25; ++b) { // 250 ms of silence: still ringing out
        l.fill(0.0f);
        r.fill(0.0f);
        eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), 480);
    }
    CHECK(eng->telemetry().active);
    for (int b = 0; b < 10; ++b) {
        l.fill(0.0f);
        r.fill(0.0f);
        eng->process(params, {172.0, 0.0, false}, l.data(), r.data(), 480);
    }
    CHECK_FALSE(eng->telemetry().active);
}

namespace {

// The lowest rate the lattice runs at (Quality 2x at 44.1 kHz).
constexpr double kTailRate = 44100.0;
constexpr int kTailFactor = 2;

// Seconds from the end of a full-scale sine burst at `hz` to the last output sample above -90 dBFS.
double burstTailSeconds(pf::Engine& eng, const pf::Params& p, double hz, double burstSeconds, double renderSeconds) {
    constexpr int kBlock = 256;
    const int burst = static_cast<int>(burstSeconds * kTailRate);
    const int total = burst + static_cast<int>(renderSeconds * kTailRate);
    const double floor = std::pow(10.0, -90.0 / 20.0);
    std::vector<float> l(kBlock), r(kBlock);
    int last = burst;
    for (int pos = 0; pos < total; pos += kBlock) {
        const int n = std::min(kBlock, total - pos);
        for (int i = 0; i < n; ++i) {
            const int at = pos + i;
            const auto v =
                at < burst ? static_cast<float>(std::sin(kTwoPi * hz * static_cast<double>(at) / kTailRate)) : 0.0f;
            l[static_cast<std::size_t>(i)] = v;
            r[static_cast<std::size_t>(i)] = v;
        }
        eng.process(p, pf::Transport{}, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            const auto at = static_cast<std::size_t>(i);
            if (pos + i >= burst &&
                std::max(std::abs(static_cast<double>(l[at])), std::abs(static_cast<double>(r[at]))) > floor)
                last = pos + i;
        }
    }
    return static_cast<double>(last - burst) / kTailRate;
}

// All seven sections in `topology`, nothing moving, the limiter off.
pf::Params ringing(pf::Topology topology, float res, float freq) {
    auto p = pf::Params::defaults();
    p[pf::ParamId::motion] = 0.0f;
    p[pf::ParamId::limit] = 0.0f;
    p[pf::ParamId::spread] = 0.0f;
    p[pf::ParamId::topology] = static_cast<float>(static_cast<int>(topology));
    p[pf::ParamId::stages] = 3.0f;
    p[pf::ParamId::res] = res;
    p[pf::ParamId::freq] = freq;
    return p;
}

// Where the section that rings longest (its 2Q / w) sits: a burst there excites it most.
double longestRingingHz(const pf::Params& p) {
    const auto lattice =
        pf::resolveLattice(p.choice(pf::ParamId::cube), p[pf::ParamId::morphX], p[pf::ParamId::morphY],
                           p[pf::ParamId::morphZ], p[pf::ParamId::freq], p[pf::ParamId::res], p[pf::ParamId::transform],
                           0.0f, nullptr, pf::kNumStages, p.choice(pf::ParamId::topology));
    double longest = 0.0, hz = 100.0;
    for (const auto& section : lattice.stages) {
        const double ring = static_cast<double>(section.poleQ) / static_cast<double>(section.poleHz);
        if (ring > longest) {
            longest = ring;
            hz = static_cast<double>(section.poleHz);
        }
    }
    return hz;
}

} // namespace

TEST_CASE("Pole Field's reported tail covers a resonant burst's decay to -90 dBFS", "[engine][tail]") {
    struct Case {
        const char* name;
        pf::Params params;
    };
    const std::array cases{
        Case{"Serial, full resonance, Freq at its lowest", ringing(pf::Topology::serial, 1.0f, -48.0f)},
        Case{"Hybrid, full resonance", ringing(pf::Topology::hybrid, 1.0f, 0.0f)},
        Case{"Parallel, full resonance", ringing(pf::Topology::parallel, 1.0f, 0.0f)},
        Case{"Serial at the default resonance", ringing(pf::Topology::serial, 0.62f, 0.0f)},
        Case{"Serial, no resonance", ringing(pf::Topology::serial, 0.0f, 0.0f)},
    };
    for (const Case& c : cases) {
        pf::Engine eng;
        eng.prepare(kTailRate, kTailFactor);
        eng.setRoutes(pf::ModRoutes{});
        const double reported = eng.tailSeconds(c.params, pf::ModRoutes{}, pf::ImprintData{});
        INFO(c.name);
        REQUIRE(std::isfinite(reported));
        const double measured = burstTailSeconds(eng, c.params, longestRingingHz(c.params), 1.0, reported + 2.0);
        INFO("it rings " << measured << " s; getTailLengthSeconds() reports " << reported
                         << " s. Engine::tailSeconds must cover how the lattice and the sub lock ring");
        CHECK(measured <= reported);
    }
}

TEST_CASE("Pole Field's reported tail reaches as far as the routes move the poles", "[engine][tail]") {
    pf::Engine eng;
    eng.prepare(48000.0, 2);
    const auto p = ringing(pf::Topology::serial, 0.3f, 0.0f);
    const double still = eng.tailSeconds(p, pf::ModRoutes{}, pf::ImprintData{});
    pf::ModRoutes sharper{};
    sharper[0] = pf::makeRoute(pf::ModSource::macro1, pf::ParamId::res, 1.0f);
    CHECK(eng.tailSeconds(p, sharper, pf::ImprintData{}) > still);
    pf::ModRoutes lower{};
    lower[0] = pf::makeRoute(pf::ModSource::mod1, pf::ParamId::freq, 0.5f);
    CHECK(eng.tailSeconds(p, lower, pf::ImprintData{}) > still);
}
