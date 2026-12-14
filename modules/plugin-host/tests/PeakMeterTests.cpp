// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/peak_meter.h>

#include <catch2/catch_test_macros.hpp>

#include <barrier>
#include <thread>

TEST_CASE("Each meter holds its largest peak until read", "[peak]") {
    hba::host::PeakSinceLastRead left, right;
    CHECK(left.takePeak() == 0.0f);
    left.publishPeak(0.9f);
    right.publishPeak(0.4f);
    left.publishPeak(0.2f);
    CHECK(left.takePeak() == 0.9f);
    CHECK(left.takePeak() == 0.0f);
    CHECK(right.takePeak() == 0.4f);
    left.publishPeak(0.2f);
    CHECK(left.takePeak() == 0.2f);
}

TEST_CASE("A block's sample peaks are the largest magnitude on each side", "[peak]") {
    const float left[] = {0.1f, -0.8f, 0.3f};
    const float right[] = {-0.2f, 0.05f, 0.4f};
    const auto peaks = hba::host::samplePeaks(left, right, 3);
    CHECK(peaks.left == 0.8f);
    CHECK(peaks.right == 0.4f);
    const auto none = hba::host::samplePeaks(left, right, 0);
    CHECK(none.left == 0.0f);
    CHECK(none.right == 0.0f);
}

TEST_CASE("A peak racing the reader belongs to exactly one interval", "[peak]") {
    hba::host::PeakSinceLastRead meter;
    std::barrier rendezvous(2);
    constexpr int rounds = 64;
    std::thread audio([&] {
        for (int i = 0; i < rounds; ++i) {
            rendezvous.arrive_and_wait();
            meter.publishPeak(0.75f);
            rendezvous.arrive_and_wait();
        }
    });
    int observedOnce = 0;
    for (int i = 0; i < rounds; ++i) {
        rendezvous.arrive_and_wait();
        const float during = meter.takePeak();
        rendezvous.arrive_and_wait();
        const float after = meter.takePeak();
        if ((during == 0.75f && after == 0.0f) || (during == 0.0f && after == 0.75f))
            ++observedOnce;
    }
    audio.join();
    CHECK(observedOnce == rounds);
}
