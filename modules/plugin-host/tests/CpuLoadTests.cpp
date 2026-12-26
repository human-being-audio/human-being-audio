// SPDX-License-Identifier: GPL-3.0-or-later
// The CPU figure the top bar shows (hba/host/cpu_load.h) is each block's wall time over its own duration, smoothed.
#include <hba/host/cpu_load.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <vector>

namespace {

using Clock = hba::host::CpuLoad::Clock;

// A processor that spends a known share of each block's duration in a busy loop, timed as a plug-in times its
// processBlock; it also times each loop on its own, to know what the figure should read.
struct BusyProcessor {
    hba::host::CpuLoad cpu;
    double sampleRate = 48000.0;
    std::vector<double> spent; // seconds each block took, as timed here

    void processBlock(int numSamples, double share) {
        const auto scope = cpu.measure(numSamples);
        const auto start = Clock::now();
        const auto until = start + std::chrono::duration_cast<Clock::duration>(
                                       std::chrono::duration<double>(share * numSamples / sampleRate));
        volatile double sink = 0.0;
        while (Clock::now() < until)
            sink = sink + 1.0;
        spent.push_back(std::chrono::duration<double>(Clock::now() - start).count());
    }
};

} // namespace

TEST_CASE("A block that takes a quarter of its duration reads 25 %", "[cpu]") {
    hba::host::CpuLoad cpu;
    cpu.prepare(48000.0);
    CHECK(cpu.load() == 0.0f);
    cpu.add(0.0025, 480); // 2.5 ms of a 10 ms block
    CHECK(cpu.load() == Catch::Approx(0.25).margin(1.0e-6));
    for (int i = 0; i < 100; ++i)
        cpu.add(0.0025, 480);
    CHECK(cpu.load() == Catch::Approx(0.25).margin(1.0e-6));
    // Preparing again starts the reading again.
    cpu.prepare(44100.0);
    CHECK(cpu.load() == 0.0f);
    cpu.add(0.001, 441);
    CHECK(cpu.load() == Catch::Approx(0.1).margin(1.0e-6));
}

TEST_CASE("The figure follows a change over a third of a second of audio, whatever the block size", "[cpu]") {
    for (const int block : {32, 480, 4096}) {
        CAPTURE(block);
        hba::host::CpuLoad cpu;
        cpu.prepare(48000.0);
        const double duration = block / 48000.0;
        cpu.add(0.25 * duration, block);
        const int blocks = static_cast<int>(std::lround(hba::host::CpuLoad::kSmoothingSeconds / duration));
        for (int i = 0; i < blocks; ++i)
            cpu.add(0.5 * duration, block);
        // One time constant: 63 % of the way from 25 % to 50 %.
        const double moved = 1.0 - std::exp(-blocks * duration / hba::host::CpuLoad::kSmoothingSeconds);
        CHECK(cpu.load() == Catch::Approx(0.25 + 0.25 * moved).margin(1.0e-5));
        CHECK(moved == Catch::Approx(1.0 - std::exp(-1.0)).margin(0.06));
    }
}

TEST_CASE("A processor that busy-waits a quarter of each block reads what it spent", "[cpu]") {
    BusyProcessor processor;
    processor.cpu.prepare(processor.sampleRate);
    constexpr int kBlock = 480; // 10 ms
    const double duration = kBlock / processor.sampleRate;
    const double follow = 1.0 - std::exp(-duration / hba::host::CpuLoad::kSmoothingSeconds);
    double loops = 0.0, calls = 0.0;
    for (int i = 0; i < 120; ++i) {
        const auto before = Clock::now();
        processor.processBlock(kBlock, 0.25);
        const double call = std::chrono::duration<double>(Clock::now() - before).count() / duration;
        const double loop = processor.spent.back() / duration;
        loops = i == 0 ? loop : loops + follow * (loop - loops);
        calls = i == 0 ? call : calls + follow * (call - calls);
    }
    INFO("read " << processor.cpu.load() << ", the loops took " << loops << " and the calls around them " << calls);
    // The scope opens before each loop and closes after it, inside the call. A loaded machine can pause the thread
    // between any two of these clock reads, so only their order is sure.
    CHECK(processor.cpu.load() >= static_cast<float>(loops) - 1.0e-6f);
    CHECK(processor.cpu.load() <= static_cast<float>(calls) + 1.0e-6f);
    CHECK(processor.cpu.load() >= 0.245f);
}
