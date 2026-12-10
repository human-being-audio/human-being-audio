// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/stereo_analysis.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

namespace {

constexpr int kRing = 8192;
constexpr int kBands = 32;

// The loudest band of one spectrum of a tone at (fractional) `bin` of the analyzer's transform. Where these tones
// sit each band spans several bins, so the loudest band reads the peak bin itself.
template <int FftOrder>
float loudestBandDb(double amplitudeLeft, double amplitudeRight, double bin, double sampleRate = 32000.0) {
    // A JUCE AbstractFifo holds one sample fewer than its size, so the queue is the larger.
    using Analyzer = hba::host::StereoAnalyzerBase<2, 2 * kRing, kRing, FftOrder, kBands>;
    auto analyzer = std::make_unique<Analyzer>();
    const double hz = bin * sampleRate / Analyzer::kFftSize;
    std::vector<float> left(kRing), right(kRing);
    for (std::size_t i = 0; i < left.size(); ++i) {
        const double phase = 2.0 * std::numbers::pi * hz * static_cast<double>(i) / sampleRate;
        left[i] = static_cast<float>(amplitudeLeft * std::sin(phase));
        right[i] = static_cast<float>(amplitudeRight * std::sin(phase));
    }
    analyzer->pushChannels({left.data(), right.data()}, kRing);
    float peakLeft = 0.0f, peakRight = 0.0f;
    analyzer->drainQueue(0, 1, peakLeft, peakRight);
    std::array<float, kBands> bands{};
    analyzer->computeSpectrum(0, 1, sampleRate, 0.0f, bands);
    return *std::ranges::max_element(bands);
}

} // namespace

TEST_CASE("A full-scale sine centred on a bin reads 0 dBFS", "[analysis]") {
    // 1 kHz at 32 kHz lands on bin 128 of 4096 and bin 256 of 8192.
    CHECK(loudestBandDb<12>(1.0, 1.0, 128.0) == Catch::Approx(0.0).margin(0.01));
    CHECK(loudestBandDb<13>(1.0, 1.0, 256.0) == Catch::Approx(0.0).margin(0.01));
}

TEST_CASE("A sine centred on a bin reads its amplitude in dBFS", "[analysis]") {
    for (const double amplitude : {0.5, 0.1, 0.01}) {
        for (const double bin : {16.0, 128.0, 1024.0}) {
            INFO("amplitude " << amplitude << ", bin " << bin);
            const double expected = 20.0 * std::log10(amplitude);
            CHECK(loudestBandDb<12>(amplitude, amplitude, bin) == Catch::Approx(expected).margin(0.01));
            CHECK(loudestBandDb<13>(amplitude, amplitude, 2.0 * bin) == Catch::Approx(expected).margin(0.01));
        }
    }
}

TEST_CASE("A tone in one channel reads the power mean of the two, 3 dB down", "[analysis]") {
    CHECK(loudestBandDb<12>(1.0, 0.0, 128.0) == Catch::Approx(-3.0103).margin(0.01));
    CHECK(loudestBandDb<12>(0.0, 1.0, 128.0) == Catch::Approx(-3.0103).margin(0.01));
}

TEST_CASE("A sine half a bin off reads the Hann window's scalloping loss", "[analysis]") {
    CHECK(loudestBandDb<12>(1.0, 1.0, 128.5) == Catch::Approx(-1.42).margin(0.02));
    CHECK(loudestBandDb<13>(1.0, 1.0, 256.5) == Catch::Approx(-1.42).margin(0.02));
}

TEST_CASE("An analyzer too small to draw a spectrum still meters", "[analysis]") {
    hba::host::StereoAnalyzerBase<2, 64, 4, 2, 1> meterOnly;
    const std::vector<float> half(48, 0.5f), quarter(48, -0.25f);
    meterOnly.pushChannels({half.data(), quarter.data()}, 48);
    float peakLeft = 0.0f, peakRight = 0.0f;
    meterOnly.drainQueue(0, 1, peakLeft, peakRight);
    float leftDb = 0.0f, rightDb = 0.0f;
    meterOnly.updatePeakMeters(peakLeft, peakRight, 0.0f, leftDb, rightDb);
    CHECK(leftDb == Catch::Approx(-6.0206).margin(0.001));
    CHECK(rightDb == Catch::Approx(-12.0412).margin(0.001));
}
