// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mathematical truth tests verifying Skewline's Giant-FFT group-delay and phase-scaling identities
// against Apel (DAFx26) and Välimäki et al. (DAFx25 / JAES 2026).
#include "sk/giant_fft.h"
#include "sk/params.h"

#include <hba/core/test/allocations.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace {

double rmsDiffDb(const std::vector<float>& a, const std::vector<float>& b) {
    double err = 0.0, ref = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
        err += d * d;
        ref += static_cast<double>(b[i]) * static_cast<double>(b[i]);
    }
    if (ref < 1.0e-18)
        return -160.0;
    return 10.0 * std::log10(std::max(1.0e-18, err / ref));
}

double windowEnergy(const std::vector<float>& x, std::size_t start, std::size_t len) {
    double e = 0.0;
    for (std::size_t i = start; i < std::min(x.size(), start + len); ++i)
        e += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return e;
}

} // namespace

TEST_CASE("Giant FFT measures Dirac impulse group delay within 0.05 samples", "[truth]") {
    constexpr int N = 4096;
    constexpr int n0 = 1375;
    std::vector<float> impulse(N, 0.0f);
    impulse[n0] = 1.0f;

    sk::GroupDelayTransformer tr;
    tr.prepare(N);
    std::vector<float> tau(N / 2 + 1), mag(N / 2 + 1);
    tr.measureGroupDelay(impulse.data(), N, N, tau.data(), mag.data());

    float worstErr = 0.0f;
    for (int k = 1; k <= N / 2; ++k)
        worstErr = std::max(worstErr, std::fabs(tau[static_cast<std::size_t>(k)] - static_cast<float>(n0)));
    CHECK(worstErr < 0.05f);
}

TEST_CASE("Pure identity transform nulls below -100 dB", "[truth]") {
    constexpr int L = 4096;
    std::vector<float> inL(L), inR(L), outL(L), outR(L);
    for (int i = 0; i < L; ++i) {
        const double t = static_cast<double>(i) / 48000.0;
        inL[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::sin(2.0 * std::numbers::pi * 220.0 * t) +
                                                              0.2 * std::sin(2.0 * std::numbers::pi * 1760.0 * t));
        inR[static_cast<std::size_t>(i)] = static_cast<float>(0.35 * std::cos(2.0 * std::numbers::pi * 330.0 * t));
    }

    sk::GroupDelayTransformer tr;
    tr.prepare(8192);
    sk::TransformSettings s{};
    s.taper = 0.0f;
    s.crestSafe = 0.0f;
    sk::FieldReport rep{};
    tr.process(inL.data(), inR.data(), outL.data(), outR.data(), L, s, rep, false);

    CHECK(rmsDiffDb(outL, inL) < -100.0);
    CHECK(rmsDiffDb(outR, inR) < -100.0);
}

TEST_CASE("Linear-phase uniform shift reproduces x[n - dt] below -90 dB", "[truth]") {
    constexpr int L = 4096;
    constexpr int dt = 512;
    std::vector<float> in(L, 0.0f), expected(L, 0.0f), outL(L), outR(L);
    for (int i = 200; i < 900; ++i) {
        const double w = 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * (i - 200) / 700.0));
        in[static_cast<std::size_t>(i)] =
            static_cast<float>(w * 0.5 * std::sin(2.0 * std::numbers::pi * 660.0 * i / 48000.0));
    }
    for (int i = dt; i < L; ++i)
        expected[static_cast<std::size_t>(i)] = in[static_cast<std::size_t>(i - dt)];

    sk::GroupDelayTransformer tr;
    tr.prepare(8192);
    sk::TransformSettings s{};
    s.padMode = 0; // linear 2x
    s.taper = 0.0f;
    s.subPivotHz = 20.0f;
    s.crestSafe = 0.0f;
    s.uniformShiftSamples = static_cast<double>(dt);
    sk::FieldReport rep{};
    tr.process(in.data(), in.data(), outL.data(), outR.data(), L, s, rep, false);

    CHECK(rmsDiffDb(outL, expected) < -90.0);
}

TEST_CASE("Zero-phase conversion produces a time-symmetric palindrome (DAFx25)", "[truth]") {
    constexpr int L = 4096;
    std::vector<float> in(L, 0.0f), outL(L), outR(L), mirrored(L);
    for (int i = 100; i < 1600; ++i) {
        const double e = std::exp(-static_cast<double>(i - 100) / 260.0);
        in[static_cast<std::size_t>(i)] =
            static_cast<float>(e * (0.4 * std::sin(2.0 * std::numbers::pi * 440.0 * i / 48000.0) +
                                    0.2 * std::sin(2.0 * std::numbers::pi * 1320.0 * i / 48000.0)));
    }

    sk::GroupDelayTransformer tr;
    tr.prepare(4096);
    sk::TransformSettings s{};
    s.padMode = 1; // circular 1x so palindrome fills [0, L) around center
    s.taper = 0.0f;
    s.subPivotHz = 20.0f;
    s.phaseScale = 0.0f;
    s.phaseMix = 1.0f;
    s.useFullFftCenter = true;
    s.crestSafe = 0.0f;
    sk::FieldReport rep{};
    tr.process(in.data(), in.data(), outL.data(), outR.data(), L, s, rep, false);

    for (int i = 0; i < L; ++i)
        mirrored[static_cast<std::size_t>(i)] = outL[static_cast<std::size_t>(L - 1 - i)];
    CHECK(rmsDiffDb(outL, mirrored) < -70.0);
}

TEST_CASE("Apel DAFx26 reverse reordering swaps distinct temporal-spectral bursts", "[truth]") {
    constexpr int L = 8192;
    constexpr double sr = 48000.0;
    std::vector<float> in(L, 0.0f), outL(L), outR(L);
    // Burst A (440 Hz) centered near sample 1600; Burst B (2400 Hz) centered near sample 6000.
    for (int i = 0; i < 1200; ++i) {
        const double w = std::sin(std::numbers::pi * i / 1200.0);
        in[static_cast<std::size_t>(1000 + i)] =
            static_cast<float>(0.5 * w * std::sin(2.0 * std::numbers::pi * 440.0 * i / sr));
        in[static_cast<std::size_t>(5400 + i)] =
            static_cast<float>(0.5 * w * std::sin(2.0 * std::numbers::pi * 2400.0 * i / sr));
    }

    sk::GroupDelayTransformer tr;
    tr.prepare(16384);
    sk::TransformSettings s{};
    s.padMode = 0;
    s.taper = 0.0f;
    s.subPivotHz = 20.0f;
    s.focus = 0.55f;
    s.cohesion = 0.65f;
    s.reorderMode = static_cast<int>(sk::ReorderMode::reverse);
    s.reorder = 1.0f;
    s.crestSafe = 0.0f;
    sk::FieldReport rep{};
    tr.process(in.data(), in.data(), outL.data(), outR.data(), L, s, rep, true);

    // Measure high-frequency (>1500 Hz via simple 1st difference proxy) energy in early vs late halves.
    auto hfDiff = [](const std::vector<float>& x, std::size_t start, std::size_t len) {
        double e = 0.0;
        for (std::size_t i = start + 1; i < start + len; ++i) {
            const double d = static_cast<double>(x[i]) - static_cast<double>(x[i - 1]);
            e += d * d;
        }
        return e;
    };
    // Before reordering, HF burst sits strictly in late half.
    CHECK(hfDiff(in, 4096, 4096) > 5.0 * hfDiff(in, 0, 4096));
    // After Reverse reordering, HF burst moves to the early half.
    CHECK(hfDiff(outL, 0, 4096) > 2.0 * hfDiff(outL, 4096, 4096));
    CHECK(windowEnergy(outL, 0, 8192) > 0.1 * windowEnergy(in, 0, 8192));
}

TEST_CASE("Sub Pivot keeps low sine untouched while highs shift", "[truth]") {
    constexpr int L = 8192;
    constexpr double sr = 48000.0;
    // Exact integer cycle count in Circular 1x mode isolates subMask(58.59 Hz, 140 Hz) == 0.0 cleanly.
    const double freq = 10.0 * sr / static_cast<double>(L);
    std::vector<float> low(L), outL(L), outR(L);
    for (int i = 0; i < L; ++i)
        low[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::sin(2.0 * std::numbers::pi * freq * i / sr));

    sk::GroupDelayTransformer tr;
    tr.prepare(16384);
    sk::TransformSettings s{};
    s.padMode = 1;
    s.taper = 0.0f;
    s.subPivotHz = 140.0f;
    s.phaseScale = 0.0f;
    s.shear = 0.9f;
    s.crestSafe = 0.0f;
    sk::FieldReport rep{};
    tr.process(low.data(), low.data(), outL.data(), outR.data(), L, s, rep, false);

    CHECK(rmsDiffDb(outL, low) < -65.0);
}

TEST_CASE("Fractional phase scaling preserves impulse coherence without wrap echoes", "[truth]") {
    constexpr int L = 8192;
    constexpr int n0 = 2500;
    constexpr float c = 0.42f;
    constexpr float center = 0.5f;
    std::vector<float> imp(L, 0.0f), outL(L), outR(L);
    imp[n0] = 1.0f;

    sk::GroupDelayTransformer tr;
    tr.prepare(16384);
    sk::TransformSettings s{};
    s.padMode = 0; // linear 2x
    s.taper = 0.0f;
    s.subPivotHz = 20.0f;
    s.phaseScale = c;
    s.phaseMix = 1.0f;
    s.center = center;
    s.crestSafe = 0.0f;
    sk::FieldReport rep{};
    tr.process(imp.data(), imp.data(), outL.data(), outR.data(), L, s, rep, false);

    const double expectedPos = c * static_cast<double>(n0) + (1.0 - c) * (center * static_cast<double>(L - 1));
    const auto targetIdx = static_cast<std::size_t>(std::llround(expectedPos));
    const double totalE = windowEnergy(outL, 0, L);
    const double localE = windowEnergy(outL, targetIdx >= 16 ? targetIdx - 16 : 0, 33);
    CHECK(totalE > 0.9);
    CHECK(localE / totalE > 0.985);
}

TEST_CASE("Integrated continuous group delay puts Bounce ping at intended arrival time", "[truth]") {
    constexpr int L = 32768;
    constexpr double sr = 48000.0;
    constexpr int start = 8000;
    std::vector<float> in(L, 0.0f), outL(L), outR(L);
    for (int i = 0; i < 2000; ++i) {
        const double tt = static_cast<double>(i) / sr;
        in[static_cast<std::size_t>(start + i)] =
            static_cast<float>(0.6 * std::exp(-tt / 0.015) * std::sin(2.0 * std::numbers::pi * 800.0 * tt));
    }

    sk::GroupDelayTransformer tr;
    tr.prepare(65536);
    sk::TransformSettings s{};
    s.padMode = 0;
    s.taper = 0.0f;
    s.subPivotHz = 120.0f;
    s.phaseScale = 1.0f;
    s.bounce = 0.65f;
    s.bounceRate = 6.0f;
    s.bouncePhaseDeg = 0.0f;
    s.crestSafe = 0.0f;
    sk::FieldReport rep{};
    tr.process(in.data(), in.data(), outL.data(), outR.data(), L, s, rep, false);

    // Intended shift at 800 Hz: 0.65 * 0.22 * L * sin(2*pi * 6 * log2(800/20)/log2(1000)).
    const double fNorm = std::log2(800.0 / 20.0) / std::log2(1000.0);
    const double intendedShift = 0.65 * 0.22 * static_cast<double>(L) * std::sin(2.0 * std::numbers::pi * 6.0 * fNorm);
    const double expectedPeak = static_cast<double>(start + 200) + intendedShift;

    std::size_t peakIdx = 0;
    float peakVal = 0.0f;
    for (std::size_t i = 0; i < static_cast<std::size_t>(L); ++i) {
        const float a = std::fabs(outL[i]);
        if (a > peakVal) {
            peakVal = a;
            peakIdx = i;
        }
    }
    CHECK(std::fabs(static_cast<double>(peakIdx) - expectedPeak) < 1200.0);
}
namespace {
sk::TransformSettings fullBand() {
    sk::TransformSettings s;
    s.taper = 0.0f;
    s.crestSafe = 0.0f;
    s.subPivotHz = 20.0f;
    return s;
}

double toneLevel(const std::vector<float>& signal, int start, int frames, double hz) {
    double i = 0.0, q = 0.0;
    for (int k = 0; k < frames; ++k) {
        const double phase = 2.0 * std::numbers::pi * k * hz / 48000.0;
        const double x = signal[static_cast<std::size_t>(start + k)];
        i += x * std::cos(phase);
        q += x * std::sin(phase);
    }
    return std::hypot(i, q) / frames;
}
} // namespace

TEST_CASE("Re-preparing a 16k FFT rebuilds its index and twiddle tables", "[truth]") {
    constexpr int n = 16384;
    sk::GiantFft fft;
    for (int pass = 0; pass < 2; ++pass) {
        fft.prepare(sk::kMaxGiantFftSize);
        fft.configure(n);
        std::vector<float> re(n), im(n);
        re[353] = 1.0f;
        fft.transform(re.data(), im.data(), false);
        CHECK(std::hypot(re[1], im[1]) == Catch::Approx(1.0).margin(1e-6));
        fft.transform(re.data(), im.data(), true);
        CHECK(re[353] == Catch::Approx(1.0).margin(1e-6));
        CHECK(windowEnergy(re, 0, n) == Catch::Approx(1.0).margin(1e-6));
    }
}

TEST_CASE("Every order puts each event into its intended chronological slot", "[truth]") {
    constexpr int n = 16384;
    constexpr std::array hz{2800.0, 450.0, 1250.0, 3400.0};
    constexpr std::array amplitude{0.45, 0.6, 0.2, 0.35};
    constexpr std::array<int, 4> start{1000, 4800, 8600, 12400};
    constexpr std::array<std::array<int, 4>, static_cast<std::size_t>(sk::ReorderMode::count)> slots{{{0, 1, 2, 3},
                                                                                                      {3, 2, 1, 0},
                                                                                                      {1, 2, 0, 3},
                                                                                                      {3, 0, 2, 1},
                                                                                                      {1, 0, 3, 2},
                                                                                                      {2, 3, 0, 1},
                                                                                                      {0, 3, 1, 2},
                                                                                                      {1, 0, 2, 3}}};
    constexpr int frames = 2000;
    std::vector<float> in(n), left(n), right(n);
    for (std::size_t source = 0; source < hz.size(); ++source) {
        for (int j = 0; j < frames; ++j) {
            const double env = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * j / frames);
            in[static_cast<std::size_t>(start[source] + j)] =
                static_cast<float>(amplitude[source] * env * std::sin(2 * std::numbers::pi * j * hz[source] / 48000.0));
        }
    }
    sk::GroupDelayTransformer tr;
    tr.prepare(2 * n);
    auto settings = fullBand();
    settings.cohesion = 0.6f;
    settings.focus = 0.65f;
    settings.reorder = 1.0f;
    settings.seed = 1;
    sk::FieldReport r;
    for (std::size_t mode = 0; mode < slots.size(); ++mode) {
        settings.reorderMode = static_cast<int>(mode);
        tr.process(in.data(), in.data(), left.data(), right.data(), n, settings, r, false);
        CAPTURE(mode);
        REQUIRE(r.clusterCount == 4);
        for (std::size_t dest = 0; dest < start.size(); ++dest) {
            CAPTURE(dest);
            for (std::size_t source = 0; source < hz.size(); ++source) {
                CAPTURE(source);
                const auto level = toneLevel(left, start[dest], frames, hz[source]);
                if (slots[mode][dest] == static_cast<int>(source))
                    CHECK(level > amplitude[source] * 0.20);
                else
                    CHECK(level < 0.01);
            }
        }
    }
}

TEST_CASE("Grid divides the capture into as many steps as its label says", "[truth]") {
    constexpr int n = 15000, event = 5700;
    std::vector<float> in(n, 0.f), left(n), right(n);
    in[event] = 0.5f;
    sk::GroupDelayTransformer tr;
    tr.prepare(4 * n);
    auto settings = fullBand();
    settings.snap = 1.0f;
    sk::FieldReport report;
    const auto labels = sk::spec(sk::ParamId::snapDiv).choices;
    for (std::size_t grid = 0; grid < labels.size(); ++grid) {
        CAPTURE(labels[grid]);
        settings.snapDiv = static_cast<int>(grid);
        tr.process(in.data(), in.data(), left.data(), right.data(), n, settings, report, false);
        const double step = static_cast<double>(n) / std::stoi(std::string(labels[grid]));
        const auto peak =
            std::max_element(left.begin(), left.end(), [](float a, float b) { return std::fabs(a) < std::fabs(b); });
        CHECK(std::fabs(static_cast<double>(peak - left.begin()) - std::round(event / step) * step) <= 1.0);
    }
}

TEST_CASE("Mixed clusters preserve bass phase all the way to Sub Pivot", "[truth]") {
    constexpr int n = 16384;
    std::vector<float> in(n), left(n), right(n), diff(n);
    sk::GroupDelayTransformer tr;
    tr.prepare(n);
    auto s = fullBand();
    s.padMode = static_cast<int>(sk::PadMode::circular1x);
    s.subPivotHz = 160;
    s.cohesion = 0.8f;
    s.focus = 0.25f;
    s.unfold = 0.85f;
    s.shear = 0.32f;
    s.stereoSpread = 0.45f;
    s.phaseScale = -0.5f;
    sk::FieldReport r;
    for (int bassBin : {20, 53}) {
        for (int j = 0; j < n; ++j) {
            const double phase = 2.0 * std::numbers::pi * j / n;
            in[static_cast<std::size_t>(j)] = static_cast<float>(
                (0.5 - 0.5 * std::cos(phase)) * (0.25 * std::cos(phase * bassBin) + 0.32 * std::cos(phase * 740)));
        }
        tr.process(in.data(), in.data(), left.data(), right.data(), n, s, r, true);
        REQUIRE(r.clusterCount == 1);
        for (const auto* channel : {&left, &right}) {
            for (std::size_t i = 0; i < in.size(); ++i)
                diff[i] = (*channel)[i] - in[i];
            CHECK(toneLevel(diff, 0, n, 48000.0 * bassBin / n) < 1e-6);
            CHECK(windowEnergy(diff, 0, n) > 0.1 * windowEnergy(in, 0, n));
        }
    }
}

TEST_CASE("Circular timing wraps before zero and past the bar, Linear crops both edges", "[truth]") {
    sk::GroupDelayTransformer tr;
    tr.prepare(sk::kMaxGiantFftSize);
    sk::FieldReport r;
    for (int n : {4093, 4800, 66207}) {
        std::vector<float> in(static_cast<std::size_t>(n)), left(in), right(in);
        for (int sign : {-1, 1}) {
            const auto source = static_cast<std::size_t>(sign < 0 ? 100 : n - 100);
            const auto target = static_cast<std::size_t>(sign < 0 ? n - 200 : 200);
            in[source] = 0.5f;
            for (bool circular : {false, true}) {
                auto s = fullBand();
                s.padMode = static_cast<int>(circular ? sk::PadMode::circular1x : sk::PadMode::linear2x);
                s.uniformShiftSamples = sign * 300;
                tr.process(in.data(), in.data(), left.data(), right.data(), n, s, r);
                CAPTURE(n, sign, circular);
                if (circular)
                    CHECK(left[target] == Catch::Approx(0.5).margin(1e-5));
                else
                    CHECK(windowEnergy(left, 0, left.size()) < 1e-9);
            }
            in[source] = 0;
        }
    }
}

TEST_CASE("Field arcs agree with left channel phase reversal, center, phase mix and spread", "[truth]") {
    constexpr int n = 8192;
    std::vector<float> in(n), left(n), right(n);
    in[1600] = 0.5f;
    sk::GroupDelayTransformer tr;
    tr.prepare(2 * n);
    auto s = fullBand();
    s.phaseScale = -1;
    sk::FieldReport r;
    for (float mix : {1.0f, 0.75f}) {
        s.phaseMix = mix;
        s.center = mix == 1.0f ? 0.5f : 0.4f;
        s.stereoSpread = mix == 1.0f ? 0.0f : 0.5f;
        tr.process(in.data(), in.data(), left.data(), right.data(), n, s, r, false);
        REQUIRE(r.reportedCount > 0);
        const auto peak =
            std::max_element(left.begin(), left.end(), [](float a, float b) { return std::fabs(a) < std::fabs(b); }) -
            left.begin();
        const double center = s.center * (n - 1.0);
        const double expected = 1600 + 2 * mix * (center - 1600) - 0.08 * n * s.stereoSpread;
        CHECK(std::abs(static_cast<double>(peak) - expected) < 1.0);
        CHECK(std::abs(r.clusters[0].targetNorm * n - expected) < 0.1);
    }
}

TEST_CASE("A reversal around zero uses the capture period at both sides of the phase cut", "[truth]") {
    constexpr int n = 66207;
    sk::GroupDelayTransformer tr;
    tr.prepare(sk::kMaxGiantFftSize);
    std::vector<float> in(n), left(n), right(n);
    auto s = fullBand();
    s.padMode = static_cast<int>(sk::PadMode::circular1x);
    s.phaseScale = -1.0f;
    s.center = 0.0f;
    sk::FieldReport r;
    for (std::size_t source : {200u, 66007u}) {
        in[source] = 0.5f;
        tr.process(in.data(), in.data(), left.data(), right.data(), n, s, r);
        REQUIRE(r.reportedCount > 0);
        CHECK(left[n - source] == Catch::Approx(0.5).margin(1e-5));
        CHECK(std::abs(r.clusters[0].targetNorm * static_cast<double>(n) - static_cast<double>(n - source)) < 0.1);
        in[source] = 0.0f;
    }
}

TEST_CASE("Dense transforms keep every permutation and FFT size on preallocated storage", "[truth]") {
    constexpr int frames = 32768;
    std::vector<float> in(frames), left(frames), right(frames);
    std::uint32_t seed = 91;
    for (auto& sample : in) {
        seed = seed * 1664525u + 1013904223u;
        sample = static_cast<float>(seed >> 8) / 16777216.0f - 0.5f;
    }
    sk::GroupDelayTransformer tr;
    tr.prepare(2 * frames);
    sk::FieldReport r;
    sk::TransformSettings s;
    s.focus = 0.0f;
    s.cohesion = 0.0f;
    s.reorder = 1.0f;
    s.bounce = 0.8f;
    s.warp[5] = 0.25f;
    for (int mode = 0; mode < static_cast<int>(sk::ReorderMode::count); ++mode) {
        s.reorderMode = mode;
        s.padMode = mode % 2;
        std::size_t allocated = 0, freed = 0;
        {
            hba::core::test::Allocations heap;
            tr.process(in.data(), in.data(), left.data(), right.data(), frames, s, r);
            allocated = heap.allocated();
            freed = heap.freed();
        }
        CAPTURE(mode);
        REQUIRE(r.clusterCount == sk::kMaxClusters);
        CHECK(allocated == 0);
        CHECK(freed == 0);
    }
}
