// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mathematical & physical truth tests for Wakefield's 2D nonlinear PDE, CFL bound, WetTone law,
// and cross-platform GPU-vs-CPU numerical equivalence.
#include "wk/engine.h"
#include "wk/wavefield_math.h"
#include "wk/wet_tone.h"

#if defined(WK_TEST_GPU_COMPUTE)
#include "wk/gpu_backend.h"
#endif

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

TEST_CASE("Jury / tangent-CFL stability bound holds across 200 adversarial parameter points", "[truth]") {
    wk::CpuWavefieldSolver solver;
    solver.prepare(32);

    std::uint32_t rng = 0x574B4644u;
    const auto rand01 = [&]() -> float {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<float>(rng >> 8) / 16777216.0f;
    };

    std::array<wk::StepParams, 64> batch{};
    std::array<float, 64> outL{}, outR{};
    for (int trial = 0; trial < 200; ++trial) {
        solver.clear();
        wk::StepParams base{};
        base.lambda0Sq = 0.05f + 0.55f * rand01();
        base.lambdaHeadroom = 0.50f * rand01();
        base.muSq = 0.06f * rand01();
        base.betaNonlinear = 1200.0f * rand01();
        base.buckleGain = 0.06f * rand01();
        base.sigma0 = 0.002f * rand01();
        base.sigma1 = 0.04f * rand01();
        base.nlDamp = 0.02f * rand01();
        base.clampShape = static_cast<std::uint32_t>(trial % 5);
        base.clampPos = 0.15f + 0.75f * rand01();
        base.clampStiff = 48.0f * rand01();
        base.clampDamp = 0.45f * rand01();
        base.floquetDepth = 0.35f * rand01();
        base.floquetOrder = wk::kFloquetOrders[static_cast<std::size_t>(trial % 4)];
        base.edgeAbsorb = static_cast<std::uint32_t>(trial & 1);
        base.bowGain = 0.35f * rand01();
        base.wakeGain = 0.55f * rand01();
        wk::enforceStability(base);

        const float eig =
            (16.0f / 3.0f) * (1.0f + base.floquetDepth) * (base.lambda0Sq + 1.125f * base.lambdaHeadroom) +
            64.0f * base.muSq + 32.0f * base.sigma1;
        REQUIRE(eig <= 3.65f);

        for (int s = 0; s < 64; ++s) {
            batch[static_cast<std::size_t>(s)] = base;
            batch[static_cast<std::size_t>(s)].excX = 8.0f + 16.0f * (static_cast<float>(s) / 64.0f);
            batch[static_cast<std::size_t>(s)].excY = 16.0f;
            batch[static_cast<std::size_t>(s)].excVx = 0.5f;
            batch[static_cast<std::size_t>(s)].audioIn = (s < 4) ? 6.0f : 0.0f;
            batch[static_cast<std::size_t>(s)].floquetPhase = static_cast<float>(s) * 0.05f;
            batch[static_cast<std::size_t>(s)].pickLX = 20.0f;
            batch[static_cast<std::size_t>(s)].pickLY = 12.0f;
            batch[static_cast<std::size_t>(s)].pickRX = 20.0f;
            batch[static_cast<std::size_t>(s)].pickRY = 20.0f;
        }
        solver.processBatch(batch.data(), 64, outL.data(), outR.data());
        for (int s = 0; s < 64; ++s) {
            REQUIRE(std::isfinite(outL[static_cast<std::size_t>(s)]));
            REQUIRE(std::isfinite(outR[static_cast<std::size_t>(s)]));
            REQUIRE(std::fabs(outL[static_cast<std::size_t>(s)]) < 30.0f);
            REQUIRE(std::fabs(outR[static_cast<std::size_t>(s)]) < 30.0f);
        }
    }
}

TEST_CASE("Rigid Sliding Vice clamp shifts resonant pitch upward as active cavity shrinks", "[truth]") {
    auto fundamentalHz = [](float clampPos, float clampStiff) {
        wk::CpuWavefieldSolver solver;
        solver.prepare(48);
        constexpr int kSteps = 2048;
        std::vector<wk::StepParams> steps(kSteps);
        std::vector<float> outL(kSteps), outR(kSteps);
        for (int s = 0; s < kSteps; ++s) {
            auto& p = steps[static_cast<std::size_t>(s)];
            p.lambda0Sq = 0.16f;
            p.lambdaHeadroom = 0.0f;
            p.muSq = 0.0f;
            p.sigma0 = 0.0001f;
            p.sigma1 = 0.0003f;
            p.excX = 10.0f;
            p.excY = 24.0f;
            p.excRadiusSq = 1.0f / (2.0f * 3.5f * 3.5f);
            p.pickLX = 12.0f;
            p.pickLY = 24.0f;
            p.pickRX = 12.0f;
            p.pickRY = 24.0f;
            p.pickupVelBlend = 0.0f; // displacement readout isolates fundamental standing mode cleanly
            p.clampShape = 1u;
            p.clampPos = clampPos;
            p.clampStiff = clampStiff;
            p.audioIn = (s < 80) ? std::sin(std::numbers::pi_v<float> * static_cast<float>(s) / 80.0f) : 0.0f;
            wk::enforceStability(p);
        }
        solver.processBatch(steps.data(), kSteps, outL.data(), outR.data());

        double bestHz = 0.0;
        double bestMag = -1.0;
        for (double hz = 200.0; hz <= 2000.0; hz += 15.0) {
            double re = 0.0, im = 0.0;
            for (int s = 128; s < kSteps; ++s) {
                const double w = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(s - 128) /
                                                      static_cast<double>(kSteps - 128));
                const double ph = 2.0 * std::numbers::pi * hz * static_cast<double>(s) / 48000.0;
                const double x = static_cast<double>(outL[static_cast<std::size_t>(s)]) * w;
                re += x * std::cos(ph);
                im += x * std::sin(ph);
            }
            const double mag = std::hypot(re, im);
            if (mag > bestMag) {
                bestMag = mag;
                bestHz = hz;
            }
        }
        return bestHz;
    };
    const double openHz = fundamentalHz(0.92f, 0.0f);
    const double tightHz = fundamentalHz(0.45f, 36.0f);
    CAPTURE(openHz, tightHz);
    CHECK(tightHz > openHz * 1.25);
}

TEST_CASE("WetTone enforces mono low end below Sub Pivot while preserving high stereo width", "[truth]") {
    constexpr double sr = 48000.0;
    const auto split = hba::dsp::butterworth(140.0, sr);
    const auto tilt = hba::dsp::TiltCoefs::make(0.0, sr);
    wk::WetTone tone;

    // Pure opposing-phase 50 Hz stereo signal -> must collapse to near zero difference when subMono = true.
    double diffLow = 0.0;
    for (int i = 0; i < 4800; ++i) {
        const double x = std::sin(2.0 * std::numbers::pi * 50.0 * i / sr);
        const auto [yL, yR] = tone.process(x, -x, split, tilt, true);
        if (i >= 2400)
            diffLow += (yL - yR) * (yL - yR);
    }
    CHECK(std::sqrt(diffLow / 2400.0) < 0.05);

    // Pure opposing-phase 3000 Hz stereo signal -> must preserve stereo width.
    tone.reset();
    double diffHi = 0.0;
    for (int i = 0; i < 4800; ++i) {
        const double x = std::sin(2.0 * std::numbers::pi * 3000.0 * i / sr);
        const auto [yL, yR] = tone.process(x, -x, split, tilt, true);
        if (i >= 2400)
            diffHi += (yL - yR) * (yL - yR);
    }
    CHECK(std::sqrt(diffHi / 2400.0) > 1.2);
}

#if defined(WK_TEST_GPU_COMPUTE)
TEST_CASE("Active GPU compute backend matches exact CPU reference solver across Bronze Plate, Membrane, and Floquet",
          "[truth][gpu]") {
    auto gpu = wk::createComputeBackend(false);
    REQUIRE(gpu != nullptr);
    constexpr int gridN = 64;
    REQUIRE(gpu->prepare(gridN, wk::kGpuBatchSize));

    wk::CpuWavefieldSolver cpu;
    cpu.prepare(gridN);

    for (int mode = 0; mode < 3; ++mode) {
        gpu->clear();
        cpu.clear();

        wk::BatchJob job{};
        job.gridN = gridN;
        job.count = wk::kGpuBatchSize;
        job.clearBefore = true;

        for (int s = 0; s < wk::kGpuBatchSize; ++s) {
            auto& p = job.params[static_cast<std::size_t>(s)];
            p.excX = 20.0f + 12.0f * (static_cast<float>(s) / static_cast<float>(wk::kGpuBatchSize));
            p.excY = 28.0f + 4.0f * std::sin(static_cast<float>(s) * 0.06f);
            p.excVx = 12.0f / static_cast<float>(wk::kGpuBatchSize);
            p.excVy = 4.0f * 0.06f * std::cos(static_cast<float>(s) * 0.06f);
            p.pickLX = 44.0f;
            p.pickLY = 22.0f;
            p.pickRX = 44.0f;
            p.pickRY = 42.0f;
            p.audioIn = (s < 28) ? 1.5f * std::sin(std::numbers::pi_v<float> * static_cast<float>(s) / 28.0f) : 0.0f;
            if (mode == 0) {
                p.lambda0Sq = 0.14f;
                p.lambdaHeadroom = 0.22f;
                p.muSq = 0.015f;
                p.betaNonlinear = 320.0f;
                p.buckleGain = 0.02f;
                p.bowGain = 0.12f;
                p.wakeGain = 0.25f;
            } else if (mode == 1) {
                p.lambda0Sq = 0.035f;
                p.lambdaHeadroom = 0.16f;
                p.muSq = 0.0f;
                p.betaNonlinear = 420.0f;
                p.clampShape = 2u;
                p.clampPos = 0.16f;
                p.clampStiff = 28.0f;
                p.wakeGain = 0.42f;
            } else {
                p.lambda0Sq = 0.16f;
                p.lambdaHeadroom = 0.08f;
                p.muSq = 0.0f;
                p.floquetDepth = 0.28f;
                p.floquetOrder = 12.0f;
                p.floquetPhase = static_cast<float>(s) * 0.025f;
            }
            wk::enforceStability(p);
        }

        std::array<float, wk::kGpuBatchSize> cpuL{}, cpuR{};
        cpu.processBatch(job.params.data(), wk::kGpuBatchSize, cpuL.data(), cpuR.data());
        gpu->processBatch(job);

        float maxErr = 0.0f;
        float peakSig = 0.0f;
        for (int s = 0; s < wk::kGpuBatchSize; ++s) {
            const auto us = static_cast<std::size_t>(s);
            REQUIRE(std::isfinite(job.outL[us]));
            REQUIRE(std::isfinite(job.outR[us]));
            maxErr = std::max(maxErr, std::fabs(job.outL[us] - cpuL[us]));
            maxErr = std::max(maxErr, std::fabs(job.outR[us] - cpuR[us]));
            peakSig = std::max(peakSig, std::fabs(cpuL[us]));
        }
        CAPTURE(mode, gpu->deviceName(), maxErr, peakSig);
        CHECK(peakSig > 1.0e-3f);
        CHECK(maxErr < 5.0e-4f);
    }
}
#endif
