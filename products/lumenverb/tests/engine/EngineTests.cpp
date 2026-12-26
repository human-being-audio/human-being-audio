#include "ap/engine.h"

#include <hba/core/test/click.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {
double rmsOf(const std::vector<float>& l, const std::vector<float>& r, std::size_t from, std::size_t to) {
    double sum = 0.0;
    const std::size_t n = to > from ? to - from : 1u;
    for (std::size_t i = from; i < to; ++i)
        sum += 0.5 * (static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i]);
    return std::sqrt(sum / static_cast<double>(n));
}

// What the wet sound of a steady 110 Hz sine plays above 5.5 kHz while `from` turns into `to` over `seconds`, in dBFS.
double moveDb(const ap::Params& from, const ap::Params& to, double seconds = 0.0) {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 64;
    constexpr int kMove = 38400;
    const ap::Transport tr{};
    ap::Engine eng;
    eng.prepare(kSr, kBlock);
    const auto samples = static_cast<std::size_t>(kMove + kSr * (0.4 + seconds));
    std::vector<float> l(samples), r(samples);
    for (std::size_t i = 0; i < samples; ++i) {
        const double fadeIn = std::min(1.0, static_cast<double>(i) / (0.05 * kSr));
        l[i] = r[i] =
            static_cast<float>(0.25 * fadeIn * std::sin(2.0 * 3.14159265358979 * 110.0 * static_cast<double>(i) / kSr));
    }
    for (int pos = 0; pos < static_cast<int>(samples); pos += kBlock) {
        const double t = (pos - kMove) / kSr;
        const auto moved = static_cast<float>(t < 0.0 ? 0.0 : std::min(1.0, t / std::max(seconds, 1.0e-9)));
        ap::Params p = from;
        for (std::size_t i = 0; i < p.values.size(); ++i)
            p.values[i] += moved * (to.values[i] - from.values[i]);
        eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(kBlock, static_cast<int>(samples) - pos));
    }
    return std::max(hba::core::test::peakAboveDb(l, kSr, kMove - 2400),
                    hba::core::test::peakAboveDb(r, kSr, kMove - 2400));
}

// The wet sound alone, with nothing in it that plays above a low sine by itself.
ap::Params wetOnly() {
    ap::Params p = ap::Params::defaults();
    p[ap::ParamId::mix] = 1.0f;
    p[ap::ParamId::limit] = 0.0f;
    p[ap::ParamId::drive] = 0.0f;
    p[ap::ParamId::subLock] = 0.0f;
    p[ap::ParamId::lowCut] = 20.0f;
    p[ap::ParamId::tilt] = 0.0f;
    return p;
}
} // namespace

TEST_CASE("Lumenverb DVN non-exponential suction swell builds late energy relative to tight decay", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kN = 48000;
    ap::Engine eng;
    eng.prepare(kSr, 256);

    const auto runShape = [&](float shape) {
        eng.reset();
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::mix] = 1.0f;
        p[ap::ParamId::balance] = -1.0f; // Pure DVN chamber
        p[ap::ParamId::dvnLength] = 600.0f;
        p[ap::ParamId::shape] = shape;
        p[ap::ParamId::preDelay] = 0.0f;
        p[ap::ParamId::shield] = 0.0f;
        p[ap::ParamId::subLock] = 0.0f;
        p[ap::ParamId::lowCut] = 20.0f;
        p[ap::ParamId::highCut] = 20000.0f;
        p[ap::ParamId::limit] = 0.0f;

        std::vector<float> l(kN, 0.0f), r(kN, 0.0f);
        for (int i = 0; i < 64; ++i) {
            const float burst = 0.5f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
            l[static_cast<std::size_t>(i)] = burst;
            r[static_cast<std::size_t>(i)] = burst;
        }
        const ap::Transport tr{172.0, 0.0, true};
        for (int pos = 0; pos < kN; pos += 256)
            eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, kN - pos));
        const double early = rmsOf(l, r, 1000, 9000);
        const double late = rmsOf(l, r, 18000, 27500);
        return late / std::max(early, 1.0e-9);
    };

    const double ratioTight = runShape(-0.95f);
    const double ratioSwell = runShape(+0.95f);
    CHECK(ratioTight < 0.25);
    CHECK(ratioSwell > 2.0);
}

TEST_CASE("Lumenverb Choke door silences active tail cleanly without clicks or blowups", "[engine]") {
    constexpr double kSr = 48000.0;
    ap::Engine eng;
    eng.prepare(kSr, 256);

    ap::Params p = ap::Params::defaults();
    p[ap::ParamId::mix] = 1.0f;
    p[ap::ParamId::decay] = 8000.0f;
    p[ap::ParamId::shimmer] = 0.6f;
    p[ap::ParamId::chokeTime] = 10.0f;
    const ap::Transport tr{172.0, 0.0, true};

    // Excite the chamber for 0.25 s, ring for 0.25 s, then slam Choke for 0.25 s.
    std::vector<float> l(36000, 0.0f), r(36000, 0.0f);
    for (int i = 0; i < 2048; ++i) {
        const float v = 0.45f * std::sin(2.0f * 3.14159265f * 330.0f * static_cast<float>(i) / 48000.0f);
        l[static_cast<std::size_t>(i)] = v;
        r[static_cast<std::size_t>(i)] = v;
    }
    for (int pos = 0; pos < 36000; pos += 256) {
        if (pos >= 24000)
            p[ap::ParamId::choke] = 1.0f;
        eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, 36000 - pos));
    }

    const double beforeChoke = rmsOf(l, r, 18000, 23000);
    const double afterChoke = rmsOf(l, r, 26000, 35000);
    CHECK(beforeChoke > 0.01);
    CHECK(afterChoke < 1.0e-4);
}

TEST_CASE("Lumenverb DAFx-26 nonlinear shimmer and Freeze stay strictly bounded under extreme settings", "[engine]") {
    constexpr double kSr = 48000.0;
    ap::Engine eng;
    eng.prepare(kSr, 256);

    ap::Params p = ap::Params::defaults();
    p[ap::ParamId::mix] = 1.0f;
    p[ap::ParamId::balance] = 1.0f;
    p[ap::ParamId::decay] = 24000.0f;
    p[ap::ParamId::shimmer] = 1.0f;
    p[ap::ParamId::shimmerShift] = static_cast<float>(ap::ShimmerShift::octFifth);
    p[ap::ParamId::drive] = 1.0f;
    p[ap::ParamId::diffusion] = 1.0f;
    p[ap::ParamId::limit] = 0.0f; // test raw tank stability WITHOUT limiter!
    const ap::Transport tr{172.0, 0.0, true};

    std::vector<float> l(256), r(256);
    float peak = 0.0f;
    double tailEnergy = 0.0;
    // 5 seconds of full-tilt nonlinear shimmer + Freeze engaged halfway.
    for (int b = 0; b < 940; ++b) {
        for (int i = 0; i < 256; ++i) {
            const float x =
                (b < 20) ? 0.6f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(b * 256 + i) / 48000.0f)
                         : 0.0f;
            l[static_cast<std::size_t>(i)] = x;
            r[static_cast<std::size_t>(i)] = -x;
        }
        if (b == 120)
            p[ap::ParamId::freeze] = 1.0f;
        eng.process(p, tr, l.data(), r.data(), 256);
        for (int i = 0; i < 256; ++i) {
            REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
            peak = std::max({peak, std::abs(l[static_cast<std::size_t>(i)]), std::abs(r[static_cast<std::size_t>(i)])});
            if (b >= 800)
                tailEnergy += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
        }
    }
    CHECK(peak < 2.5f);
    CHECK(tailEnergy > 0.1); // Freeze truly sustains energy
}

TEST_CASE("Sub Shield keeps stereo low end strictly mono below lowCut", "[engine]") {
    constexpr double kSr = 48000.0;
    ap::Engine eng;
    eng.prepare(kSr, 256);

    ap::Params p = ap::Params::defaults();
    p[ap::ParamId::lowCut] = 150.0f;
    p[ap::ParamId::subLock] = 1.0f;
    p[ap::ParamId::mix] = 0.6f;
    p[ap::ParamId::limit] = 0.0f;
    const ap::Transport tr{172.0, 0.0, true};

    // Feed a hard-panned 55 Hz sub sine (L only) — output L and R must match closely!
    std::vector<float> l(16384), r(16384);
    for (int i = 0; i < 16384; ++i) {
        l[static_cast<std::size_t>(i)] = 0.5f * std::sin(2.0f * 3.14159265f * 55.0f * static_cast<float>(i) / 48000.0f);
        r[static_cast<std::size_t>(i)] = 0.0f;
    }
    for (int pos = 0; pos < 16384; pos += 256)
        eng.process(p, tr, l.data() + pos, r.data() + pos, 256);

    double sideSq = 0.0, midSq = 0.0;
    for (int i = 8192; i < 16384; ++i) {
        const double mid = 0.5 * (l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)]);
        const double side = 0.5 * (l[static_cast<std::size_t>(i)] - r[static_cast<std::size_t>(i)]);
        midSq += mid * mid;
        sideSq += side * side;
    }
    const double sideRatioDb = 10.0 * std::log10(std::max(sideSq, 1.0e-18) / std::max(midSq, 1.0e-18));
    CHECK(sideRatioDb < -24.0);
}

TEST_CASE("Sidechain Ducking attenuates wet tail proportionally to sidechain key", "[engine]") {
    constexpr double kSr = 48000.0;
    ap::Engine eng;
    eng.prepare(kSr, 256);

    const auto runDuck = [&](float duckAmt, bool keyPresent) {
        eng.reset();
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::mix] = 1.0f;
        p[ap::ParamId::duck] = duckAmt;
        p[ap::ParamId::envSource] = static_cast<float>(ap::EnvSource::sidechain);
        p[ap::ParamId::envAttack] = 2.0f;
        p[ap::ParamId::envRelease] = 80.0f;
        p[ap::ParamId::limit] = 0.0f;
        const ap::Transport tr{172.0, 0.0, true};

        std::vector<float> l(16384), r(16384), sc(16384, 0.0f);
        for (int i = 0; i < 16384; ++i) {
            const float x = 0.35f * std::sin(2.0f * 3.14159265f * 660.0f * static_cast<float>(i) / 48000.0f);
            l[static_cast<std::size_t>(i)] = x;
            r[static_cast<std::size_t>(i)] = x;
            if (keyPresent)
                sc[static_cast<std::size_t>(i)] =
                    0.9f * std::sin(2.0f * 3.14159265f * 100.0f * static_cast<float>(i) / 48000.0f);
        }
        for (int pos = 0; pos < 16384; pos += 256)
            eng.process(p, tr, l.data() + pos, r.data() + pos, 256, sc.data() + pos, sc.data() + pos);
        return rmsOf(l, r, 8192, 16384);
    };

    const double openRms = runDuck(0.9f, false);
    const double duckedRms = runDuck(0.9f, true);
    CHECK(openRms > 0.02);
    CHECK(duckedRms < openRms * 0.35);
}

TEST_CASE("Playable MIDI Door gates and chokes active reverb tails cleanly", "[engine]") {
    constexpr double kSr = 48000.0;
    ap::Engine eng;
    eng.prepare(kSr, 256);
    const ap::Transport tr{172.0, 0.0, true};

    // Mode 1: MIDI Choke — noteOn slams active tail shut.
    {
        eng.reset();
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::mix] = 1.0f;
        p[ap::ParamId::decay] = 8000.0f;
        p[ap::ParamId::chokeTime] = 8.0f;
        p[ap::ParamId::midiDoor] = static_cast<float>(ap::MidiDoor::choke);

        std::vector<float> l(36000, 0.0f), r(36000, 0.0f);
        for (int i = 0; i < 2048; ++i)
            l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
                0.45f * std::sin(2.0f * 3.14159265f * 330.0f * static_cast<float>(i) / 48000.0f);
        bool triggered = false;
        for (int pos = 0; pos < 36000; pos += 256) {
            if (!triggered && pos >= 24000) {
                eng.noteOn(60);
                triggered = true;
            }
            eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, 36000 - pos));
        }
        CHECK(rmsOf(l, r, 16000, 22000) > 0.01);
        CHECK(rmsOf(l, r, 26000, 35000) < 1.0e-4);
    }

    // Mode 2: MIDI Gate — reverb sounds while note held, shuts cleanly after noteOff.
    {
        eng.reset();
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::mix] = 1.0f;
        p[ap::ParamId::decay] = 6000.0f;
        p[ap::ParamId::chokeTime] = 8.0f;
        p[ap::ParamId::midiDoor] = static_cast<float>(ap::MidiDoor::gate);

        eng.noteOn(60);
        std::vector<float> l(36000, 0.0f), r(36000, 0.0f);
        for (int i = 0; i < 2048; ++i)
            l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
                0.45f * std::sin(2.0f * 3.14159265f * 330.0f * static_cast<float>(i) / 48000.0f);
        bool released = false;
        for (int pos = 0; pos < 36000; pos += 256) {
            if (!released && pos >= 20000) {
                eng.noteOff(60);
                released = true;
            }
            eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, 36000 - pos));
        }
        CHECK(rmsOf(l, r, 12000, 19000) > 0.01);
        CHECK(rmsOf(l, r, 24000, 35000) < 1.0e-4);
    }
}

TEST_CASE("Tempo-synced DVN window tracks transport BPM and all 4 FDN geometries process cleanly", "[engine]") {
    constexpr double kSr = 48000.0;
    ap::Params p = ap::Params::defaults();
    p[ap::ParamId::dvnSync] = 1.0f;
    p[ap::ParamId::dvnBeats] = 4.0f; // 1/4 note = 1 beat
    CHECK(ap::effectiveDvnLengthMs(p, 120.0) == Catch::Approx(500.0).margin(0.1));
    CHECK(ap::effectiveDvnLengthMs(p, 172.0) == Catch::Approx(60000.0 / 172.0).margin(0.1));

    ap::Engine eng;
    eng.prepare(kSr, 256);
    const ap::Transport tr{140.0, 0.0, true};
    for (int g = 0; g < 4; ++g) {
        p[ap::ParamId::geometry] = static_cast<float>(g);
        p[ap::ParamId::decayTilt] = g % 2 == 0 ? -0.6f : +0.6f;
        std::vector<float> l(4096, 0.0f), r(4096, 0.0f);
        l[0] = r[0] = 0.6f;
        for (int pos = 0; pos < 4096; pos += 256)
            eng.process(p, tr, l.data() + pos, r.data() + pos, 256);
        for (float s : l)
            REQUIRE(std::isfinite(s));
        CHECK(rmsOf(l, r, 512, 4096) > 1.0e-4);
    }
}

TEST_CASE("Engine tailSeconds covers the real -90 dBFS ring and reports infinity on Freeze", "[engine][tail]") {
    constexpr double kSr = 48000.0;
    constexpr double kFloor = 3.16227766e-5; // -90 dBFS
    ap::Engine eng;
    eng.prepare(kSr, 256);
    const ap::Transport tr{120.0, 0.0, true};

    {
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::freeze] = 1.0f;
        CHECK(std::isinf(eng.tailSeconds(p, ap::ModRoutes{})));
    }
    {
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::decay] = 600.0f;
        const double baseTail = eng.tailSeconds(p, ap::ModRoutes{});
        ap::ModRoutes routes{};
        routes[0] = ap::makeRoute(ap::ModSource::macro1, ap::ParamId::decay, 0.8f);
        CHECK(eng.tailSeconds(p, routes) > baseTail + 1.0);
    }

    const auto measurePastTail = [&](ap::Params p) {
        eng.reset();
        const double reported = eng.tailSeconds(p, ap::ModRoutes{});
        REQUIRE(std::isfinite(reported));
        REQUIRE(reported > 0.5);
        const int tailSamples = static_cast<int>(std::ceil(reported * kSr));
        const int burstSamples = 256;
        const int totalSamples = burstSamples + tailSamples + 4096;
        std::vector<float> l(256), r(256);
        double peakAfterTail = 0.0;
        for (int pos = 0; pos < totalSamples; pos += 256) {
            const int n = std::min(256, totalSamples - pos);
            for (int i = 0; i < n; ++i) {
                const int idx = pos + i;
                const float x = idx < burstSamples
                                    ? 0.9f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(idx) / 48000.0f)
                                    : 0.0f;
                l[static_cast<std::size_t>(i)] = x;
                r[static_cast<std::size_t>(i)] = x;
            }
            eng.process(p, tr, l.data(), r.data(), n);
            if (pos >= burstSamples + tailSamples) {
                for (int i = 0; i < n; ++i)
                    peakAfterTail = std::max(peakAfterTail,
                                             std::max(std::abs(static_cast<double>(l[static_cast<std::size_t>(i)])),
                                                      std::abs(static_cast<double>(r[static_cast<std::size_t>(i)]))));
            }
        }
        CAPTURE(reported, peakAfterTail);
        CHECK(peakAfterTail <= kFloor);
    };

    {
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::mix] = 1.0f;
        p[ap::ParamId::balance] = 0.5f;
        p[ap::ParamId::geometry] = static_cast<float>(ap::FdnGeometry::cathedral);
        p[ap::ParamId::decay] = 1200.0f;
        p[ap::ParamId::decayTilt] = -0.8f;
        p[ap::ParamId::shimmer] = 0.5f;
        p[ap::ParamId::drive] = 0.5f;
        p[ap::ParamId::limit] = 0.0f;
        measurePastTail(p);
    }
    {
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::mix] = 1.0f;
        p[ap::ParamId::balance] = -1.0f;
        p[ap::ParamId::shape] = 1.0f;
        p[ap::ParamId::dvnLength] = 1400.0f;
        p[ap::ParamId::preDelay] = 120.0f;
        p[ap::ParamId::decay] = 300.0f;
        p[ap::ParamId::limit] = 0.0f;
        measurePastTail(p);
    }
    // The FDN rings on from the velvet window, loudest at its end under full Suction.
    for (const float decayMs : {900.0f, 1200.0f, 1800.0f}) {
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::mix] = 1.0f;
        p[ap::ParamId::balance] = 1.0f;
        p[ap::ParamId::shape] = 1.0f;
        p[ap::ParamId::dvnLength] = 2000.0f;
        p[ap::ParamId::decay] = decayMs;
        p[ap::ParamId::limit] = 0.0f;
        measurePastTail(p);
    }
}

TEST_CASE("Dry Mono Sub Shield sums flat within 0.05 dB at the LR4 crossover with zero phase notch",
          "[engine][truth]") {
    constexpr double kSr = 48000.0;
    constexpr double kCrossHz = 120.0;
    ap::Engine eng;
    eng.prepare(kSr, 256);

    ap::Params p = ap::Params::defaults();
    p[ap::ParamId::mix] = 0.0f;
    p[ap::ParamId::subLock] = 1.0f;
    p[ap::ParamId::lowCut] = static_cast<float>(kCrossHz);
    p[ap::ParamId::limit] = 0.0f;

    const int n = 16384;
    std::vector<float> l(static_cast<std::size_t>(n)), r(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        const float s = 0.5f * std::sin(2.0f * 3.14159265f * static_cast<float>(kCrossHz) * static_cast<float>(i) /
                                        static_cast<float>(kSr));
        l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] = s;
    }
    const double inRms = rmsOf(l, r, 4096, n);
    const ap::Transport tr{120.0, 0.0, true};
    for (int pos = 0; pos < n; pos += 256)
        eng.process(p, tr, l.data() + pos, r.data() + pos, 256);
    const double outRms = rmsOf(l, r, 4096, n);
    const double errDb = 20.0 * std::log10(std::max(outRms, 1.0e-9) / std::max(inRms, 1.0e-9));
    CAPTURE(errDb);
    CHECK(std::abs(errDb) < 0.05);
}

TEST_CASE("Turning Sub Shield on or off while audio plays does not click", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 64;
    const ap::Transport tr{};
    for (const float mix : {0.0f, 1.0f}) {
        for (const bool turnedOn : {false, true}) {
            // Each is near a crest where the switch lands.
            for (const double hz : {52.0, 112.0, 440.0}) {
                ap::Engine eng;
                eng.prepare(kSr, kBlock);
                ap::Params p = ap::Params::defaults();
                p[ap::ParamId::mix] = mix;
                p[ap::ParamId::limit] = 0.0f;

                // The largest second difference while a sine plays: a step in it stands far above the sine's own.
                double phase = 0.0, prev = 0.0, prev2 = 0.0;
                const auto roughness = [&](bool on, int blocks) {
                    p[ap::ParamId::subLock] = on ? 1.0f : 0.0f;
                    std::vector<float> l(kBlock), r(kBlock);
                    double worst = 0.0;
                    for (int b = 0; b < blocks; ++b) {
                        for (int i = 0; i < kBlock; ++i) {
                            l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
                                static_cast<float>(0.5 * std::sin(phase));
                            phase += 2.0 * 3.14159265358979 * hz / kSr;
                        }
                        eng.process(p, tr, l.data(), r.data(), kBlock);
                        for (const float x : l) {
                            worst = std::max(worst, std::abs(static_cast<double>(x) - 2.0 * prev + prev2));
                            prev2 = prev;
                            prev = static_cast<double>(x);
                        }
                    }
                    return worst;
                };
                roughness(!turnedOn, 700);
                const double before = roughness(!turnedOn, 100);
                const double change = roughness(turnedOn, 100);
                roughness(turnedOn, 700);
                const double after = roughness(turnedOn, 100);
                CAPTURE(mix, turnedOn, hz, before, after);
                CHECK(change < 4.0 * std::max(before, after));
            }
        }
    }
}

TEST_CASE("Density, Chorus and Shimmer move without a click", "[engine]") {
    struct Control {
        ap::ParamId id;
        double limitDb; // between what a step in it plays and what its glide does
    };
    using enum ap::ParamId;
    for (const auto& [id, limitDb] : {Control{dvnDensity, -45.0}, Control{modDepth, -65.0}, Control{shimmer, -65.0}}) {
        ap::Params low = wetOnly(), high = wetOnly();
        low[id] = ap::spec(id).min;
        high[id] = ap::spec(id).max;
        const double up = moveDb(low, high), down = moveDb(high, low), drawn = moveDb(low, high, 0.2);
        INFO(ap::spec(id).key << " up " << up << " dB, down " << down << " dB, drawn up " << drawn << " dB; held low "
                              << moveDb(low, low) << " dB, high " << moveDb(high, high) << " dB");
        CHECK(std::max({up, down, drawn}) < limitDb);
    }
}

TEST_CASE("Choke and Freeze take hold and let go without a click", "[engine]") {
    for (const auto id : {ap::ParamId::choke, ap::ParamId::freeze}) {
        ap::Params on = wetOnly();
        on[id] = 1.0f;
        INFO(ap::spec(id).key << " on " << moveDb(wetOnly(), on) << " dB, off " << moveDb(on, wetOnly()) << " dB");
        CHECK(moveDb(wetOnly(), on) < -65.0);
        CHECK(moveDb(on, wetOnly()) < -65.0);
    }
}

TEST_CASE("Chambers frozen from the start, or while their audio is cleared, take nothing in", "[engine]") {
    for (const bool cleared : {false, true}) {
        CAPTURE(cleared);
        ap::Engine eng;
        eng.prepare(48000.0, 256);
        ap::Params p = wetOnly();
        const auto play = [&] {
            std::vector<float> l(24064, 0.25f), r(24064, 0.25f);
            for (std::size_t pos = 0; pos < l.size(); pos += 256)
                eng.process(p, ap::Transport{}, l.data() + pos, r.data() + pos, 256);
            return rmsOf(l, r, 0, l.size());
        };
        if (cleared) {
            CHECK(play() > 1.0e-3);
            eng.clearAudio();
        }
        p[ap::ParamId::freeze] = 1.0f;
        CHECK(play() < 1.0e-6);
    }
}
