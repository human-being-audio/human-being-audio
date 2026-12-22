// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Precision truth tests: measure the engine's actual DSP classes with hba::dsp::probe against every
// curve the editor draws (ap/space.h), verify exact reported latency by impulse, and verify
// rate-independent RT60 decay from 44.1 to 96 kHz.
#include "ap/engine.h"
#include "ap/space.h"
#include "tone_stage.h"

#include <hba/dsp/probe.h>
#include <hba/dsp/scattering.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

TEST_CASE("ToneStage measured sine response matches drawn wetToneResponse within 0.05 dB", "[engine][truth]") {
    for (double sr : {48000.0, 96000.0}) {
        ap::internal::ToneStage stage;
        stage.prepare(sr);

        struct Setting {
            double lowCut, highCut, tilt;
        };
        const Setting settings[] = {
            {80.0, 12000.0, 0.0},
            {240.0, 4200.0, -6.5},
            {45.0, 16000.0, +8.0},
        };
        const double freqs[] = {35.0, 100.0, 350.0, 1000.0, 3200.0, 8500.0, 15000.0};

        for (const auto& s : settings) {
            stage.reset();
            stage.update(s.lowCut, s.highCut, s.tilt);
            for (double hz : freqs) {
                stage.reset();
                const double measured =
                    hba::dsp::probe::gainDbAt([&](double x) { return stage.processChannel(0, x); }, hz, sr);
                const double expected =
                    hba::dsp::probe::toDb(std::abs(ap::wetToneResponse(hz, s.lowCut, s.highCut, s.tilt, sr)));
                INFO("sr=" << sr << " hz=" << hz << " lo=" << s.lowCut << " hi=" << s.highCut << " tilt=" << s.tilt);
                CHECK(measured == Catch::Approx(expected).margin(0.05));
            }
        }
    }
}

TEST_CASE("BoxcarDelayBuffer measured sine response matches analytical dvnPulseMagnitude within 0.05 dB",
          "[engine][truth]") {
    constexpr double sr = 48000.0;
    ap::internal::BoxcarDelayBuffer buf;
    buf.prepare(1024);

    for (double w : {1.0, 4.0, 10.0}) {
        for (double hz : {100.0, 600.0, 1800.0, 3200.0}) {
            buf.reset();
            const double measured = hba::dsp::probe::gainDbAt(
                [&](double x) {
                    buf.push(x);
                    return buf.readBoxcar(0.0, w);
                },
                hz, sr);
            const double expected = hba::dsp::probe::toDb(hba::dsp::dvnPulseMagnitude(hz, w, sr));
            INFO("width=" << w << " hz=" << hz);
            CHECK(measured == Catch::Approx(expected).margin(0.05));
        }
    }
}

TEST_CASE("Engine reported latencySamples equals measured dry impulse peak delay", "[engine][truth]") {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        ap::Engine eng;
        eng.prepare(sr, 256);
        const int reported = eng.latencySamples();

        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::mix] = 0.0f;     // Pure dry path
        p[ap::ParamId::subLock] = 0.0f; // No LR4 allpass dispersion on dry
        p[ap::ParamId::limit] = 0.0f;   // Limiter still runs constant-latency delay line
        const ap::Transport tr{172.0, 0.0, false};

        std::vector<float> l(512, 0.0f), r(512, 0.0f);
        l[0] = r[0] = 0.8f;
        eng.process(p, tr, l.data(), r.data(), 512);

        int peakIdx = 0;
        float peakVal = 0.0f;
        for (int i = 0; i < 512; ++i) {
            if (std::abs(l[static_cast<std::size_t>(i)]) > peakVal) {
                peakVal = std::abs(l[static_cast<std::size_t>(i)]);
                peakIdx = i;
            }
        }
        INFO("sr=" << sr << " reported=" << reported << " peakIdx=" << peakIdx);
        CHECK(peakIdx == reported);
        CHECK(peakVal == Catch::Approx(0.8f).margin(0.01f));
    }
}

TEST_CASE("FDN RT60 decay holds consistently across 48 kHz and 96 kHz", "[engine][truth]") {
    const auto measureDecayDb = [](double sr) {
        ap::Engine eng;
        eng.prepare(sr, 256);
        ap::Params p = ap::Params::defaults();
        p[ap::ParamId::mix] = 1.0f;
        p[ap::ParamId::balance] = 1.0f;  // Pure FDN
        p[ap::ParamId::decay] = 1500.0f; // -60 dB at 1.5 s -> ~-20 dB per 0.5 s
        p[ap::ParamId::highCut] = 20000.0f;
        p[ap::ParamId::lowCut] = 20.0f;
        p[ap::ParamId::subLock] = 0.0f;
        p[ap::ParamId::shimmer] = 0.0f;
        p[ap::ParamId::drive] = 0.0f;
        p[ap::ParamId::limit] = 0.0f;
        const ap::Transport tr{172.0, 0.0, true};

        const int total = static_cast<int>(1.5 * sr);
        std::vector<float> l(static_cast<std::size_t>(total), 0.0f), r(static_cast<std::size_t>(total), 0.0f);
        for (int i = 0; i < static_cast<int>(0.02 * sr); ++i) {
            const float x =
                0.5f * std::sin(2.0f * 3.14159265f * 500.0f * static_cast<float>(i) / static_cast<float>(sr));
            l[static_cast<std::size_t>(i)] = x;
            r[static_cast<std::size_t>(i)] = -x;
        }
        for (int pos = 0; pos < total; pos += 256)
            eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, total - pos));

        const auto winDb = [&](double t0, double t1) {
            const auto i0 = static_cast<std::size_t>(t0 * sr);
            const auto i1 = static_cast<std::size_t>(t1 * sr);
            double sum = 0.0;
            for (std::size_t i = i0; i < i1; ++i)
                sum += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
            return 10.0 * std::log10(std::max(sum / static_cast<double>(2u * (i1 - i0)), 1.0e-18));
        };
        return winDb(0.25, 0.40) - winDb(0.75, 0.90); // 0.5 s drop should be ~20 dB!
    };

    const double drop48 = measureDecayDb(48000.0);
    const double drop96 = measureDecayDb(96000.0);
    INFO("drop48=" << drop48 << " dB, drop96=" << drop96 << " dB (ideal 20.0 dB)");
    CHECK(drop48 == Catch::Approx(20.0).margin(3.0));
    CHECK(drop96 == Catch::Approx(drop48).margin(1.5));
}

TEST_CASE("JotShelfState measured sine response matches analytical JotShelfCoefs within 0.05 dB", "[engine][truth]") {
    for (double sr : {48000.0, 96000.0}) {
        for (double tilt : {-0.9, -0.4, 0.0, +0.4, +0.9}) {
            const auto coefs = ap::JotShelfCoefs::make(0.055, 1.8, tilt, false, sr);
            ap::internal::JotShelfState state;
            for (double hz : {40.0, 200.0, 1000.0, 4500.0, 14000.0}) {
                state.reset();
                const double measured =
                    hba::dsp::probe::gainDbAt([&](double x) { return state.process(coefs, x); }, hz, sr);
                const double expected = hba::dsp::probe::toDb(coefs.magnitudeAt(hz, sr));
                INFO("sr=" << sr << " tilt=" << tilt << " hz=" << hz);
                CHECK(measured == Catch::Approx(expected).margin(0.05));
            }
        }
    }
}

TEST_CASE("Pure-wet Send mode with Transient Shield leaks zero dry transient impulse", "[engine][truth]") {
    constexpr double sr = 48000.0;
    ap::Engine eng;
    eng.prepare(sr, 256);
    const int lat = eng.latencySamples();

    ap::Params p = ap::Params::defaults();
    p[ap::ParamId::mix] = 1.0f;       // 100% wet send bus
    p[ap::ParamId::shield] = 1.0f;    // Full transient shield
    p[ap::ParamId::preDelay] = 40.0f; // 40 ms pre-delay -> zero wet energy at dry latency sample
    p[ap::ParamId::limit] = 0.0f;
    const ap::Transport tr{172.0, 0.0, true};

    std::vector<float> l(512, 0.0f), r(512, 0.0f);
    l[0] = r[0] = 0.9f;
    eng.process(p, tr, l.data(), r.data(), 512);

    // At the exact dry latency sample (before 40 ms pre-delay arrives), pure-wet Send must be dead silent!
    CHECK(std::abs(l[static_cast<std::size_t>(lat)]) < 1.0e-5f);
    CHECK(std::abs(r[static_cast<std::size_t>(lat)]) < 1.0e-5f);
}
