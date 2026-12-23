// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/band_spectrum.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>

using Catch::Approx;

namespace {
constexpr int kBands = 160;
using Spectrum = hba::dsp::BandSpectrum<12, kBands>;

int bandAt(double hz) { return static_cast<int>(std::log10(hz / 20.0) / 3.0 * kBands); }
} // namespace

TEST_CASE("A band spectrum reads a sine at its level, in its own band", "[dsp][spectrum]") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        for (const int bin : {40, 200, 800}) {
            const double hz = bin * rate / Spectrum::kFftSize;
            INFO(hz << " Hz at " << rate);
            const auto sine = [&](int ago) {
                return static_cast<float>(0.25 * std::sin(-2.0 * hba::dsp::kPi * hz * ago / rate));
            };
            Spectrum spectrum;
            std::array<float, kBands> bands{};
            spectrum.measure(sine, sine, rate, 1.0f / 60.0f, bands);
            const auto loudest = static_cast<int>(std::max_element(bands.begin(), bands.end()) - bands.begin());
            CHECK(std::abs(loudest - bandAt(hz)) <= 1);
            CHECK(bands[static_cast<std::size_t>(loudest)] == Approx(20.0 * std::log10(0.25)).margin(0.1));
            CHECK(bands[static_cast<std::size_t>(bandAt(hz / 4.0))] < -80.0f);
        }
    }
}

TEST_CASE("A band spectrum falls at its rate when the sound stops", "[dsp][spectrum]") {
    Spectrum spectrum;
    std::array<float, kBands> before{}, after{};
    const auto noise = [](int ago) { return ((ago * 7919) % 101) / 101.0f - 0.5f; };
    const auto silence = [](int) { return 0.0f; };
    spectrum.measure(noise, noise, 48000.0, 0.0f, before);
    spectrum.measure(silence, silence, 48000.0, 0.5f, after);
    for (std::size_t band = 0; band < before.size(); ++band)
        CHECK(after[band] == Approx(std::max(before[band] - 0.5f * Spectrum::kFallDbPerSecond, Spectrum::kFloorDb)));
}
