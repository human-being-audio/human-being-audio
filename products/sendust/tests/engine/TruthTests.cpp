// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sine-probe truth tests: verify the DSP engine's measured frequency responses match the analytical
// equations in rm/tape.h drawn by the GPU editor within 0.05 dB across 48 kHz and 96 kHz.
#include "rm/engine.h"
#include "rm/tape.h"
#include "tone_stage.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

TEST_CASE("TapeToneStage measured sine response matches drawn tapeToneMagnitude within 0.05 dB", "[engine][truth]") {
    for (double sr : {48000.0, 96000.0}) {
        for (int sIdx : {0, 2, 3}) {
            const auto spd = static_cast<rm::TapeSpeed>(sIdx);
            const double bump = 0.65;
            const double gap = 0.45;
            const double wear = 0.20;
            const double tilt = sIdx == 0 ? -4.5 : +3.5;

            rm::detail::TapeToneStage stage;
            stage.prepare(sr);
            stage.setParams(spd, bump, gap, wear, tilt);

            for (double hz : {55.0, 110.0, 440.0, 1000.0, 3200.0, 8500.0}) {
                stage.reset();
                const double measuredMag = std::abs(hba::dsp::probe::responseAt(
                    [&](double x) {
                        double l = x, r = x;
                        stage.process(l, r);
                        return l;
                    },
                    hz, sr));
                const double expected = rm::tapeToneMagnitude(hz, spd, bump, gap, wear, tilt, sr);
                const double errDb = 20.0 * std::log10(std::max(measuredMag, 1.0e-12) / std::max(expected, 1.0e-12));
                CAPTURE(sr, sIdx, hz, measuredMag, expected, errDb);
                CHECK(std::abs(errDb) <= 0.05);
            }
        }
    }
}

TEST_CASE("Pure-wet Send mode with Transient Shield leaks zero dry transient impulse", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = rm::Params::defaults();
    p[rm::ParamId::mix] = 1.0f;
    p[rm::ParamId::shield] = 1.0f;
    p[rm::ParamId::headSync] = 0.0f;
    p[rm::ParamId::head1Time] = 200.0f;
    p[rm::ParamId::headPattern] = static_cast<float>(rm::HeadPattern::quarter); // earliest tap = 200 ms = 9600 smpl
    p[rm::ParamId::limit] = 0.0f;
    const rm::Transport tr{120.0, 0.0, false};

    std::vector<float> l(4096, 0.0f), r(4096, 0.0f);
    l[0] = r[0] = 1.0f;
    for (int pos = 0; pos < 4096; pos += 256)
        eng.process(p, tr, l.data() + pos, r.data() + pos, 256);

    // Before the first tape head arrives at 200 ms (9600 samples), a 100% wet Send bus must output zero dry impulse!
    double earlyPeak = 0.0;
    for (int i = 0; i < 4096; ++i)
        earlyPeak = std::max(earlyPeak, std::max(std::abs(static_cast<double>(l[static_cast<std::size_t>(i)])),
                                                 std::abs(static_cast<double>(r[static_cast<std::size_t>(i)]))));
    CHECK(earlyPeak < 1.0e-4);
}
