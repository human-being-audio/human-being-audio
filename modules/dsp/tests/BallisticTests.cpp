// SPDX-License-Identifier: AGPL-3.0-or-later
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/dsp/ballistic.h>

#include <cmath>
#include <cstdint>

namespace {

using namespace hba::dsp;

struct RunMetrics {
    double landingErrorMs = 0.0;
    double apexMeanHz = 0.0;
    double apexPitchErrCents = 0.0;
    int hitCount = 0;
};

RunMetrics runBallisticPhrase(double sr, double durSec, BallisticParams initial, bool liveBend = false,
                              double bendFrac = 0.45, double bendCurve = 0.85,
                              double bendApex = -1.0) noexcept HBA_NONBLOCKING {
    BallisticSolver solver;
    solver.prepare(sr);
    const auto totalFrames = static_cast<std::int64_t>(std::llround(durSec * sr));
    const auto bendFrame = static_cast<std::int64_t>(std::llround(bendFrac * static_cast<double>(totalFrames)));
    solver.launch(totalFrames, initial);

    BallisticParams live = initial;
    double apexHzSum = 0.0;
    int apexSamples = 0;
    int hits = 0;
    double lastInstHz = initial.targetHz;

    for (std::int64_t f = 0; f < totalFrames; ++f) {
        if (liveBend && f == bendFrame) {
            live.curve = bendCurve;
            if (bendApex > 0.0)
                live.apex = bendApex;
        }
        const auto step = solver.step(live);
        if (step.triggered)
            ++hits;
        lastInstHz = step.instHz;

        // Measure pitch accuracy inside the target hold window (using launch gravity polarity).
        const double u = step.progress;
        const bool isReverseGrav = (initial.shape == BallisticShape::gravity && initial.curve < -0.02);
        bool inApex = false;
        if (live.shape == BallisticShape::accel || (live.shape == BallisticShape::gravity && !isReverseGrav)) {
            inApex = (u >= live.apex + 0.03 && u <= 0.97);
        } else if (live.shape == BallisticShape::rebound || isReverseGrav) {
            const double hold = std::clamp(1.0 - live.apex, 0.15, 0.85);
            inApex = (u >= 0.03 && u <= hold - 0.03);
        } else if (live.shape == BallisticShape::arc) {
            double uR = 0.0, uF = 0.0;
            arcCrestBounds(live.apex, uR, uF);
            inApex = (u >= uR + 0.02 && u <= uF - 0.02);
        }
        if (inApex) {
            apexHzSum += step.instHz;
            ++apexSamples;
        }
    }

    const double phaseResidual = std::abs(static_cast<double>(solver.targetHits()) - solver.phase());
    const double errSamples = phaseResidual / std::max(lastInstHz / sr, 1.0e-9);
    RunMetrics m{};
    m.landingErrorMs = errSamples * 1000.0 / sr;
    m.apexMeanHz = apexSamples > 0 ? (apexHzSum / static_cast<double>(apexSamples)) : live.targetHz;
    m.apexPitchErrCents = 1200.0 * std::abs(std::log2(m.apexMeanHz / live.targetHz));
    m.hitCount = hits;
    return m;
}

} // namespace

TEST_CASE("BallisticSolver: exact beat-1 landing and MIDI pitch lock across all shapes", "[dsp][ballistic]") {
    constexpr double kSr = 48000.0;
    constexpr double kDurSec = 60.0 / 174.0 * 2.0; // 2 beats at 174 BPM
    constexpr double kF2 = 87.30705785825097;

    for (BallisticShape shape :
         {BallisticShape::accel, BallisticShape::rebound, BallisticShape::arc, BallisticShape::gravity}) {
        BallisticParams p{};
        p.shape = shape;
        p.startHz = 11.6;
        p.targetHz = kF2;
        p.curve = 0.35;
        p.apex = 0.68;

        const auto m = runBallisticPhrase(kSr, kDurSec, p);
        CHECK(m.landingErrorMs <= 0.001);
        CHECK(m.apexPitchErrCents <= 0.05);
        CHECK(m.hitCount >= 5);
    }

    // Reverse gravity (negative curve)
    BallisticParams antiGrav{};
    antiGrav.shape = BallisticShape::gravity;
    antiGrav.startHz = 8.0;
    antiGrav.targetHz = 110.0;
    antiGrav.curve = -0.65;
    antiGrav.apex = 0.70;
    const auto ag = runBallisticPhrase(kSr, 1.0, antiGrav);
    CHECK(ag.landingErrorMs <= 0.001);
    CHECK(ag.apexPitchErrCents <= 0.05);
}

TEST_CASE("BallisticSolver: 100-trial Monte Carlo mid-flight live bends stay sample-exact", "[dsp][ballistic]") {
    constexpr double kSr = 48000.0;
    double maxLandMs = 0.0;
    double maxCents = 0.0;

    std::uint32_t rng = 0x5EED1234u;
    auto next01 = [&rng]() -> double {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<double>((rng >> 8) & 0xFFFFFFu) / static_cast<double>(0x1000000u);
    };

    for (int trial = 0; trial < 100; ++trial) {
        const double midi = 38.0 + 18.0 * next01(); // D2..G#3
        const double targetHz = 440.0 * std::exp2((midi - 69.0) / 12.0);
        const double bpm = 90.0 + 95.0 * next01();
        const double beats = (trial % 3 == 0) ? 1.0 : ((trial % 3 == 1) ? 2.0 : 4.0);
        const double durSec = beats * 60.0 / bpm;

        BallisticParams p{};
        p.shape = static_cast<BallisticShape>(trial % 4); // accel, rebound, arc, gravity
        p.startHz = 4.0 + 12.0 * next01();
        p.targetHz = targetHz;
        p.curve = -0.4 + 0.8 * next01();
        p.apex = 0.45 + 0.30 * next01();

        const double bendFrac = 0.18 + 0.36 * next01();
        const double bendCurve =
            (p.shape == BallisticShape::gravity && p.curve >= 0.0) ? (0.1 + 0.85 * next01()) : (-0.85 + 1.7 * next01());

        const auto m = runBallisticPhrase(kSr, durSec, p, true, bendFrac, bendCurve);
        maxLandMs = std::max(maxLandMs, m.landingErrorMs);
        maxCents = std::max(maxCents, m.apexPitchErrCents);
    }

    CHECK(maxLandMs <= 0.005);
    CHECK(maxCents <= 0.15);
}

TEST_CASE("BallisticSolver: sample-rate invariance and preview monotonicity", "[dsp][ballistic]") {
    BallisticParams p{};
    p.shape = BallisticShape::accel;
    p.startHz = 8.0;
    p.targetHz = 110.0;
    p.curve = 0.25;
    p.apex = 0.72;

    const auto m44 = runBallisticPhrase(44100.0, 1.0, p);
    const auto m48 = runBallisticPhrase(48000.0, 1.0, p);
    const auto m96 = runBallisticPhrase(96000.0, 1.0, p);
    CHECK(m44.landingErrorMs <= 0.001);
    CHECK(m48.landingErrorMs <= 0.001);
    CHECK(m96.landingErrorMs <= 0.001);
    CHECK(m44.hitCount == m48.hitCount);
    CHECK(m48.hitCount == m96.hitCount);

    const auto preview = computeBallisticPreview(p, 1.0);
    CHECK(preview.totalHits == m48.hitCount);
    CHECK(preview.fusionCrossU > 0.0f);
    CHECK(preview.fusionCrossU < 0.72f);
    CHECK(fusionAmountForHz(12.0) == Catch::Approx(0.0));
    CHECK(fusionAmountForHz(30.0) > 0.25);
    CHECK(fusionAmountForHz(30.0) < 0.75);
    CHECK(fusionAmountForHz(80.0) == Catch::Approx(1.0));
}

TEST_CASE("BallisticSolver: switching into reverse gravity mid-flight latches anti-gravity deceleration",
          "[dsp][ballistic]") {
    BallisticSolver solver;
    solver.prepare(48000.0);
    BallisticParams p{};
    p.shape = BallisticShape::accel;
    p.startHz = 8.0;
    p.targetHz = 110.0;
    p.curve = -0.65;
    p.apex = 0.70;
    solver.launch(48000, p);
    for (int i = 0; i < 4800; ++i)
        (void)solver.step(p);

    // Switch accel -> stutter -> gravity with negative curve: must latch reverse gravity (hold near f1 early, slow
    // late).
    p.shape = BallisticShape::stutter;
    for (int i = 0; i < 2400; ++i)
        (void)solver.step(p);

    p.shape = BallisticShape::gravity;
    BallisticStep early{};
    for (int i = 0; i < 2400; ++i)
        early = solver.step(p);
    // At u = 0.20 < hold = 0.30, reverse gravity holds near targetHz (110 Hz); forward gravity would still be ramping
    // well below 30 Hz.
    CHECK(early.instHz > 90.0);
}
