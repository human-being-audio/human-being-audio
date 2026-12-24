// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rm/engine.h"
#include "rm/tape.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {
double rmsOf(const std::vector<float>& l, const std::vector<float>& r, int start, int end) {
    double sum = 0.0;
    const int n = std::max(1, end - start);
    for (int i = start; i < end; ++i) {
        const double a = l[static_cast<std::size_t>(i)];
        const double b = r[static_cast<std::size_t>(i)];
        sum += 0.5 * (a * a + b * b);
    }
    return std::sqrt(sum / static_cast<double>(n));
}
} // namespace

TEST_CASE("Engine reported latencySamples equals measured dry impulse peak delay", "[engine]") {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        rm::Engine eng;
        eng.prepare(sr, 256);
        const int lat = eng.latencySamples();
        REQUIRE(lat > 0);
        rm::Params p = rm::Params::defaults();
        p[rm::ParamId::mix] = 0.0f;
        p[rm::ParamId::tapeInDry] = 0.0f;
        p[rm::ParamId::limit] = 0.0f;
        const rm::Transport tr{120.0, 0.0, false};

        std::vector<float> l(1024, 0.0f), r(1024, 0.0f);
        l[0] = r[0] = 0.8f;
        for (int pos = 0; pos < 1024; pos += 256)
            eng.process(p, tr, l.data() + pos, r.data() + pos, 256);

        int peakIdx = 0;
        float peakVal = 0.0f;
        for (int i = 0; i < 1024; ++i) {
            if (std::abs(l[static_cast<std::size_t>(i)]) > peakVal) {
                peakVal = std::abs(l[static_cast<std::size_t>(i)]);
                peakIdx = i;
            }
        }
        CHECK(peakIdx == lat);
    }
}

TEST_CASE("Sub Anchor keeps delay feedback attenuated > 36 dB below split at 95% dub regeneration", "[engine]") {
    constexpr double kSr = 48000.0;
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = rm::Params::defaults();
    p[rm::ParamId::mix] = 1.0f;
    p[rm::ParamId::subLock] = 1.0f;
    p[rm::ParamId::subAnchor] = 160.0f;
    p[rm::ParamId::dubHpf] = 180.0f;
    p[rm::ParamId::feedback] = 0.95f;
    p[rm::ParamId::routing] = static_cast<float>(rm::DubRouting::kronecker);
    p[rm::ParamId::headSync] = 0.0f;
    p[rm::ParamId::head1Time] = 120.0f;
    p[rm::ParamId::limit] = 0.0f;
    const rm::Transport tr{120.0, 0.0, true};

    // Feed a smoothly windowed 45 Hz sub sine burst (well below 160 Hz Sub Anchor) and measure wet echo energy.
    constexpr int kN = 48000;
    constexpr int kBurst = 12000;
    constexpr int kFade = 1024;
    std::vector<float> l(kN, 0.0f), r(kN, 0.0f);
    for (int i = 0; i < kBurst; ++i) {
        double env = 1.0;
        if (i < kFade)
            env = 0.5 - 0.5 * std::cos(3.14159265358979323846 * static_cast<double>(i) / static_cast<double>(kFade));
        else if (i >= kBurst - kFade)
            env = 0.5 - 0.5 * std::cos(3.14159265358979323846 * static_cast<double>(kBurst - 1 - i) /
                                       static_cast<double>(kFade));
        const float x = static_cast<float>(
            0.8 * env * std::sin(2.0 * 3.14159265358979323846 * 45.0 * static_cast<double>(i) / 48000.0));
        l[static_cast<std::size_t>(i)] = x;
        r[static_cast<std::size_t>(i)] = x;
    }
    const double inRms = rmsOf(l, r, 1000, 11000);
    for (int pos = 0; pos < kN; pos += 256)
        eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, kN - pos));

    const double echoRms = rmsOf(l, r, 18000, 44000);
    const double attenDb = 20.0 * std::log10(std::max(echoRms, 1.0e-9) / inRms);
    CAPTURE(attenDb);
    CHECK(attenDb < -36.0);
}

TEST_CASE("Supercritical 115% dub feedback and Sound-on-Sound Freeze stay strictly bounded", "[engine]") {
    constexpr double kSr = 48000.0;
    rm::Engine eng;
    eng.prepare(kSr, 256);
    const rm::Transport tr{140.0, 0.0, true};

    for (int rt = 0; rt < 4; ++rt) {
        eng.reset();
        rm::Params p = rm::Params::defaults();
        p[rm::ParamId::mix] = 1.0f;
        p[rm::ParamId::routing] = static_cast<float>(rt);
        p[rm::ParamId::feedback] = 1.15f;
        p[rm::ParamId::drive] = 0.9f;
        p[rm::ParamId::dubRes] = 0.75f;
        p[rm::ParamId::limit] = 0.0f;
        p[rm::ParamId::headSync] = 0.0f;
        p[rm::ParamId::head1Time] = 80.0f;

        std::vector<float> l(48000, 0.0f), r(48000, 0.0f);
        for (int i = 0; i < 2048; ++i)
            l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
                0.7f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        double maxPeak = 0.0;
        for (int pos = 0; pos < 48000; pos += 256) {
            if (pos >= 24000)
                p[rm::ParamId::freeze] = 1.0f;
            const int n = std::min(256, 48000 - pos);
            eng.process(p, tr, l.data() + pos, r.data() + pos, n);
            for (int i = 0; i < n; ++i) {
                const double a = l[static_cast<std::size_t>(pos + i)];
                const double b = r[static_cast<std::size_t>(pos + i)];
                REQUIRE(std::isfinite(a));
                REQUIRE(std::isfinite(b));
                maxPeak = std::max(maxPeak, std::max(std::abs(a), std::abs(b)));
            }
        }
        CHECK(maxPeak < 4.0);
        CHECK(rmsOf(l, r, 32000, 47000) > 0.01);
    }
}

TEST_CASE("Fractional Hermite head glide moves smoothly with zero step clicks", "[engine]") {
    constexpr double kSr = 48000.0;
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = rm::Params::defaults();
    p[rm::ParamId::mix] = 1.0f;
    p[rm::ParamId::headSync] = 0.0f;
    p[rm::ParamId::head1Time] = 120.0f;
    p[rm::ParamId::feedback] = 0.65f;
    p[rm::ParamId::limit] = 0.0f;
    const rm::Transport tr{120.0, 0.0, true};

    std::vector<float> l(24000, 0.0f), r(24000, 0.0f);
    for (int i = 0; i < 24000; ++i)
        l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
            0.35f * std::sin(2.0f * 3.14159265f * 330.0f * static_cast<float>(i) / 48000.0f);

    for (int pos = 0; pos < 24000; pos += 256) {
        if (pos >= 12000)
            p[rm::ParamId::head1Time] = 420.0f; // abrupt tap jump smoothed by capstan inertia
        eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, 24000 - pos));
    }

    // Check max sample-to-sample jump around the tap-time transition stays smooth (no click spike)
    double maxDiff = 0.0;
    for (int i = 11500; i < 16000; ++i) {
        const double dl = std::abs(l[static_cast<std::size_t>(i)] - l[static_cast<std::size_t>(i - 1)]);
        const double dr = std::abs(r[static_cast<std::size_t>(i)] - r[static_cast<std::size_t>(i - 1)]);
        maxDiff = std::max(maxDiff, std::max(dl, dr));
    }
    CAPTURE(maxDiff);
    CHECK(maxDiff < 0.20);
}

TEST_CASE("Sidechain Ducking, MIDI Door and Tape Bus mode all work cleanly", "[engine]") {
    constexpr double kSr = 48000.0;
    const rm::Transport tr{120.0, 0.0, true};

    // 1. Sidechain ducking attenuates wet echoes
    auto runDuck = [&](bool scPresent) {
        rm::Engine eng;
        eng.prepare(kSr, 256);
        rm::Params p = rm::Params::defaults();
        p[rm::ParamId::mix] = 1.0f;
        p[rm::ParamId::duck] = 0.9f;
        p[rm::ParamId::envSource] = static_cast<float>(rm::EnvSource::sidechain);
        p[rm::ParamId::headSync] = 0.0f;
        p[rm::ParamId::head1Time] = 40.0f;
        p[rm::ParamId::limit] = 0.0f;

        std::vector<float> l(16384), r(16384), sc(16384, 0.0f);
        for (int i = 0; i < 16384; ++i) {
            const float x = 0.4f * std::sin(2.0f * 3.14159265f * 500.0f * static_cast<float>(i) / 48000.0f);
            l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] = x;
            if (scPresent)
                sc[static_cast<std::size_t>(i)] =
                    0.9f * std::sin(2.0f * 3.14159265f * 100.0f * static_cast<float>(i) / 48000.0f);
        }
        for (int pos = 0; pos < 16384; pos += 256)
            eng.process(p, tr, l.data() + pos, r.data() + pos, 256, sc.data() + pos, sc.data() + pos);
        return rmsOf(l, r, 8192, 16384);
    };
    const double openRms = runDuck(false);
    const double duckRms = runDuck(true);
    CHECK(openRms > 0.02);
    CHECK(duckRms < openRms * 0.40);

    // 2. MIDI Choke silences active dub tail
    {
        rm::Engine eng;
        eng.prepare(kSr, 256);
        rm::Params p = rm::Params::defaults();
        p[rm::ParamId::mix] = 1.0f;
        p[rm::ParamId::feedback] = 0.85f;
        p[rm::ParamId::headSync] = 0.0f;
        p[rm::ParamId::head1Time] = 60.0f;
        p[rm::ParamId::midiMode] = static_cast<float>(rm::MidiMode::choke);
        p[rm::ParamId::limit] = 0.0f;

        std::vector<float> l(32000, 0.0f), r(32000, 0.0f);
        for (int i = 0; i < 2048; ++i)
            l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
                0.5f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        bool choked = false;
        for (int pos = 0; pos < 32000; pos += 256) {
            if (!choked && pos >= 18000) {
                eng.noteOn(60);
                choked = true;
            }
            eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, 32000 - pos));
        }
        CHECK(rmsOf(l, r, 8000, 16000) > 0.01);
        CHECK(rmsOf(l, r, 21000, 31000) < 1.0e-4);
    }

    // 3. Tape Brake smoothly spins capstan motor down to 0 and recovers cleanly on release
    {
        rm::Engine eng;
        eng.prepare(kSr, 256);
        rm::Params p = rm::Params::defaults();
        p[rm::ParamId::brake] = 1.0f;
        std::vector<float> l(256, 0.2f), r(256, 0.2f);
        for (int b = 0; b < 120; ++b)
            eng.process(p, tr, l.data(), r.data(), 256);
        CHECK(eng.telemetry().motorSpeed < 0.25f);
        p[rm::ParamId::brake] = 0.0f;
        for (int b = 0; b < 120; ++b)
            eng.process(p, tr, l.data(), r.data(), 256);
        CHECK(eng.telemetry().motorSpeed > 0.85f);
    }
}

TEST_CASE("Turning Tape Bus or Sub Anchor Lock on or off while audio plays does not click", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 64;
    const rm::Transport tr{};
    struct Switch {
        rm::ParamId id;
        float mix, tapeBus, subLock;
    };
    using enum rm::ParamId;
    for (const Switch& sw :
         {Switch{tapeInDry, 0.0f, 0.0f, 0.0f}, Switch{tapeInDry, 0.0f, 0.0f, 1.0f},
          Switch{rm::ParamId::subLock, 0.0f, 1.0f, 0.0f}, Switch{rm::ParamId::subLock, 1.0f, 0.0f, 0.0f}}) {
        for (const bool turnedOn : {false, true}) {
            for (const double hz : {52.0, 112.0, 440.0}) {
                rm::Engine eng;
                eng.prepare(kSr, kBlock);
                rm::Params p = rm::Params::defaults();
                p[rm::ParamId::mix] = sw.mix;
                p[rm::ParamId::limit] = 0.0f;
                p[rm::ParamId::tapeInDry] = sw.tapeBus;
                p[rm::ParamId::subLock] = sw.subLock;

                // The largest second difference while a sine plays: a step in it stands far above the sine's own.
                double phase = 0.0, prev = 0.0, prev2 = 0.0;
                const auto roughness = [&](bool on, int blocks) {
                    p[sw.id] = on ? 1.0f : 0.0f;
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
                CAPTURE(rm::spec(sw.id).key, sw.mix, sw.subLock, turnedOn, hz, before, after);
                CHECK(change < 4.0 * std::max(before, after));
            }
        }
    }
}

TEST_CASE("A key held in MIDI Mode Freeze plays as the Freeze switch does, so it reports the same infinite tail",
          "[engine][tail]") {
    constexpr double kSr = 48000.0;
    rm::Params p = rm::Params::defaults();
    p[rm::ParamId::mix] = 1.0f;
    p[rm::ParamId::headSync] = 0.0f;
    p[rm::ParamId::head1Time] = 120.0f;
    p[rm::ParamId::feedback] = 0.55f;
    p[rm::ParamId::wear] = 0.0f;
    rm::Params byKey = p, bySwitch = p;
    byKey[rm::ParamId::midiMode] = static_cast<float>(rm::MidiMode::freeze);
    rm::Engine keyed, switched;
    keyed.prepare(kSr, 256);
    switched.prepare(kSr, 256);
    REQUIRE(std::isfinite(switched.tailSeconds(p, rm::ModRoutes{})));
    CHECK(std::isinf(keyed.tailSeconds(byKey, rm::ModRoutes{})));

    const rm::Transport tr{120.0, 0.0, true};
    constexpr int kBurst = 38 * 256; // the key and the switch land on a block
    std::vector<float> kl(256), kr(256), sl(256), sr(256);
    double worst = 0.0, frozenPeak = 0.0;
    for (int pos = 0; pos < static_cast<int>(2.0 * kSr); pos += 256) {
        if (pos == kBurst) {
            keyed.noteOn(60);
            bySwitch[rm::ParamId::freeze] = 1.0f;
        }
        for (int i = 0; i < 256; ++i) {
            const int idx = pos + i;
            const float x =
                idx < kBurst ? 0.5f * std::sin(2.0f * 3.14159265f * 330.0f * static_cast<float>(idx) / 48000.0f) : 0.0f;
            kl[static_cast<std::size_t>(i)] = kr[static_cast<std::size_t>(i)] = x;
            sl[static_cast<std::size_t>(i)] = sr[static_cast<std::size_t>(i)] = x;
        }
        keyed.process(byKey, tr, kl.data(), kr.data(), 256);
        switched.process(bySwitch, tr, sl.data(), sr.data(), 256);
        for (std::size_t i = 0; i < 256; ++i) {
            worst = std::max(worst, static_cast<double>(std::max(std::abs(kl[i] - sl[i]), std::abs(kr[i] - sr[i]))));
            if (pos >= kBurst)
                frozenPeak = std::max(frozenPeak, static_cast<double>(std::abs(kl[i])));
        }
    }
    CHECK(frozenPeak > 0.01);
    CHECK(worst == 0.0);
}

TEST_CASE("Engine tailSeconds covers real -90 dBFS echo ring and reports infinity on Freeze or >= 95% feedback",
          "[engine][tail]") {
    constexpr double kSr = 48000.0;
    constexpr double kFloor = 3.16227766e-5; // -90 dBFS
    rm::Engine eng;
    eng.prepare(kSr, 256);
    const rm::Transport tr{120.0, 0.0, true};

    {
        rm::Params p = rm::Params::defaults();
        p[rm::ParamId::freeze] = 1.0f;
        CHECK(std::isinf(eng.tailSeconds(p, rm::ModRoutes{})));
    }
    {
        rm::Params p = rm::Params::defaults();
        p[rm::ParamId::feedback] = 0.98f;
        CHECK(std::isinf(eng.tailSeconds(p, rm::ModRoutes{})));
    }
    {
        rm::Params p = rm::Params::defaults();
        p[rm::ParamId::midiMode] = static_cast<float>(rm::MidiMode::freeze);
        CHECK(std::isinf(eng.tailSeconds(p, rm::ModRoutes{})));
    }

    rm::Params p = rm::Params::defaults();
    p[rm::ParamId::mix] = 1.0f;
    p[rm::ParamId::headSync] = 0.0f;
    p[rm::ParamId::head1Time] = 120.0f;
    p[rm::ParamId::headPattern] = static_cast<float>(rm::HeadPattern::golden);
    p[rm::ParamId::routing] = static_cast<float>(rm::DubRouting::kronecker);
    p[rm::ParamId::feedback] = 0.55f;
    p[rm::ParamId::wear] = 0.0f;
    p[rm::ParamId::limit] = 0.0f;

    const double reported = eng.tailSeconds(p, rm::ModRoutes{});
    REQUIRE(std::isfinite(reported));
    REQUIRE(reported > 1.0);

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
                                ? 0.85f * std::sin(2.0f * 3.14159265f * 330.0f * static_cast<float>(idx) / 48000.0f)
                                : 0.0f;
            l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] = x;
        }
        eng.process(p, tr, l.data(), r.data(), n);
        if (pos >= burstSamples + tailSamples) {
            for (int i = 0; i < n; ++i)
                peakAfterTail =
                    std::max(peakAfterTail, std::max(std::abs(static_cast<double>(l[static_cast<std::size_t>(i)])),
                                                     std::abs(static_cast<double>(r[static_cast<std::size_t>(i)]))));
        }
    }
    CAPTURE(reported, peakAfterTail);
    CHECK(peakAfterTail <= kFloor);
}

TEST_CASE("Multi-repeat dub echoes land sample-accurately on the grid with zero oversampling drift",
          "[engine][timing]") {
    constexpr double kSr = 48000.0;
    constexpr int kTapSamples = 4800; // 100.0 ms at 48 kHz
    rm::Engine eng;
    eng.prepare(kSr, 256);

    rm::Params p = rm::Params::defaults();
    p[rm::ParamId::headSync] = 0.0f;
    p[rm::ParamId::headPattern] = static_cast<float>(rm::HeadPattern::quarter);
    p[rm::ParamId::head1Time] = 100.0f;
    p[rm::ParamId::head1Level] = 1.0f;
    p[rm::ParamId::head2Level] = 0.0f;
    p[rm::ParamId::head3Level] = 0.0f;
    p[rm::ParamId::head4Level] = 0.0f;
    p[rm::ParamId::routing] = static_cast<float>(rm::DubRouting::single);
    p[rm::ParamId::feedback] = 0.72f;
    p[rm::ParamId::crossFeed] = 0.0f;
    p[rm::ParamId::dubCutoff] = 16000.0f;
    p[rm::ParamId::dubRes] = 0.0f;
    p[rm::ParamId::dubHpf] = 20.0f;
    p[rm::ParamId::wow] = 0.0f;
    p[rm::ParamId::flutter] = 0.0f;
    p[rm::ParamId::wear] = 0.0f;
    p[rm::ParamId::headBump] = 0.0f;
    p[rm::ParamId::gapLoss] = 0.0f;
    p[rm::ParamId::tilt] = 0.0f;
    p[rm::ParamId::subLock] = 0.0f;
    p[rm::ParamId::duck] = 0.0f;
    p[rm::ParamId::shield] = 0.0f;
    p[rm::ParamId::mix] = 0.5f;
    p[rm::ParamId::limit] = 0.0f;

    const int total = 22000;
    std::vector<float> l(static_cast<std::size_t>(total), 0.0f), r(static_cast<std::size_t>(total), 0.0f);
    l[0] = r[0] = 0.6f;

    const rm::Transport tr{120.0, 0.0, true};
    for (int pos = 0; pos < total; pos += 256)
        eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, total - pos));

    const auto peakIn = [&](int lo, int hi) {
        int best = lo;
        float bestVal = -1.0f;
        for (int i = lo; i < hi; ++i) {
            const float a = std::abs(l[static_cast<std::size_t>(i)]);
            if (a > bestVal) {
                bestVal = a;
                best = i;
            }
        }
        return best;
    };

    const int dryIdx = peakIn(0, 500);
    const int e1Idx = peakIn(dryIdx + kTapSamples - 100, dryIdx + kTapSamples + 100);
    const int e2Idx = peakIn(dryIdx + 2 * kTapSamples - 100, dryIdx + 2 * kTapSamples + 100);
    const int e3Idx = peakIn(dryIdx + 3 * kTapSamples - 100, dryIdx + 3 * kTapSamples + 100);
    CAPTURE(dryIdx, e1Idx, e2Idx, e3Idx);
    CHECK(std::abs((e1Idx - dryIdx) - kTapSamples) <= 2);
    CHECK(std::abs((e2Idx - e1Idx) - kTapSamples) <= 2);
    CHECK(std::abs((e3Idx - e2Idx) - kTapSamples) <= 2);
}
