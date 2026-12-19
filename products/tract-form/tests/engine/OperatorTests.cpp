// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "../../engine/src/oscillator.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace {
using namespace tf;

constexpr double rate = 48000.;
using Wave = std::array<double, 4800>;

Wave sound(const Params& p, Articulation mouth, double pitch = 100., double age = 1.) {
    Oscillator osc;
    osc.reset(13);
    Wave wave{};
    for (std::size_t i = 0; i < wave.size(); ++i) {
        if (i % 32 == 0)
            osc.update(p, mouth, pitch, rate, 32, age + static_cast<double>(i) / rate);
        double left, right, sub;
        osc.tick(pitch, rate, left, right, sub);
        wave[i] = .5 * (left + right);
    }
    return wave;
}

double amplitude(const Wave& wave, double hz) {
    return 2. * std::abs(hba::dsp::probe::spectrumAt(wave.data(), wave.size(), hz, rate)) /
           static_cast<double>(wave.size());
}

double energy(const Wave& wave) {
    return std::inner_product(wave.begin(), wave.end(), wave.begin(), 0.) / static_cast<double>(wave.size());
}

Params isolated(int voiced, int noise = -1) {
    Params p;
    for (int i = 0; i < 8; ++i) {
        p[operatorParam(i, OperatorField::voiced)] = i == voiced ? 1.f : 0.f;
        p[operatorParam(i, OperatorField::noise)] = i == noise ? 1.f : 0.f;
    }
    p[ParamId::index] = p[ParamId::buzz] = p[ParamId::attackNoise] = 0.f;
    return p;
}

TEST_CASE("Each formant plays the displayed skirt at the note's harmonics within 0.01 dB", "[truth]") {
    const Articulation mouth{.7f, .4f};
    for (int i = 0; i < 8; ++i) {
        auto p = isolated(i);
        p[operatorParam(i, OperatorField::center)] = -3.2f;
        p[operatorParam(i, OperatorField::bandwidth)] = 250.f;
        for (float skirt : {0.f, .4f, 1.f}) {
            p[operatorParam(i, OperatorField::skirt)] = skirt;
            const auto peak = formants(p, mouth)[static_cast<std::size_t>(i)];
            const auto wave = sound(p, mouth);
            const double nearest = std::round(peak.hz / 100.) * 100.;
            const double gain = amplitude(wave, nearest) / profile(peak, nearest);
            CAPTURE(i, skirt);
            REQUIRE(gain > 1.e-4);
            for (int h = -2; h <= 6; ++h) {
                const double hz = nearest + 100. * h;
                const double ratio = amplitude(wave, hz) / (gain * profile(peak, hz));
                CAPTURE(hz, ratio);
                CHECK(std::abs(hba::dsp::probe::toDb(ratio)) < .01);
            }
            CHECK(amplitude(wave, nearest + 50.) < 1.e-9);
        }
    }
}

TEST_CASE("On a 60 Hz bass the two moving resonances identify all five vowels", "[operators]") {
    constexpr std::array vowels{Articulation{.95f, .24f}, Articulation{.52f, .73f}, Articulation{.07f, .95f},
                                Articulation{.53f, .03f}, Articulation{.08f, .09f}};
    constexpr double f0 = 60.;
    for (std::size_t i = 0; i < vowels.size(); ++i) {
        const auto wave = sound(Params{}, vowels[i], f0);
        for (std::size_t j = 0; j < 2; ++j) {
            const double expected = hba::dsp::VowelFilter::kFormants[i][j];
            const double nearest = f0 * std::round(expected / f0);
            const double level = amplitude(wave, nearest);
            CAPTURE(i, j, nearest, level);
            CHECK(level > .04);
            CHECK(level > amplitude(wave, nearest - 2. * f0));
            CHECK(level > amplitude(wave, nearest + 2. * f0));
        }
    }
}

TEST_CASE("Beyond Nyquist the voiced skirt stops instead of folding into the note", "[truth]") {
    auto p = isolated(7);
    p[operatorParam(7, OperatorField::center)] = 16.f;
    p[operatorParam(7, OperatorField::bandwidth)] = 2400.f;
    const auto wave = sound(p, {}, 3250.);
    REQUIRE(amplitude(wave, 6. * 3250.) > .0001);
    CHECK(amplitude(wave, rate - 8. * 3250.) < 1.e-9);
    CHECK(amplitude(wave, rate - 9. * 3250.) < 1.e-9);
    CHECK(amplitude(wave, 0.) < 1.e-9);
    CHECK(energy(sound(p, {}, 30000.)) == 0.);
}

TEST_CASE("Rising pitch bends drop the previous harmonic budget before crossfading", "[operators]") {
    Oscillator oscillator;
    oscillator.reset(0);
    const auto p = isolated(1);
    double left, right, sub;
    oscillator.update(p, {}, 100., rate, 32, 0.);
    for (int i = 0; i < 32; ++i)
        oscillator.tick(100., rate, left, right, sub);
    // A glide can cross Nyquist inside one control period.
    oscillator.tick(27000., rate, left, right, sub);
    CHECK(std::abs(left) + std::abs(right) == 0.);
    oscillator.update(p, {}, 100., rate, 32, .1);
    oscillator.update(p, {}, 27000., rate, 32, .2);
    oscillator.tick(27000., rate, left, right, sub);
    CHECK(std::abs(left) + std::abs(right) == 0.);
}

TEST_CASE("Unvoiced operators work as noise sources and as separate FM inputs", "[operators]") {
    for (int i = 0; i < 8; ++i) {
        CAPTURE(i);
        auto p = isolated(-1, i);
        REQUIRE(energy(sound(p, {})) == 0.);
        CHECK(energy(sound(p, {.5f, .5f, 1.f})) > 1.e-6);
        p[ParamId::attackNoise] = 1.f;
        CHECK(energy(sound(p, {}, 100., 0.)) > 1.e-6);

        p = isolated(i, i);
        const auto clean = sound(p, {});
        p[ParamId::index] = .9f;
        const auto paired = sound(p, {});
        p[ParamId::algorithm] = 2.f / 3.f;
        const auto mirrored = sound(p, {});
        Wave changed{}, blocked{};
        for (std::size_t j = 0; j < clean.size(); ++j) {
            changed[j] = paired[j] - clean[j];
            blocked[j] = mirrored[j] - clean[j];
        }
        CHECK(energy(changed) > .01 * energy(clean));
        CHECK(energy(blocked) < 1.e-10 * energy(clean));
    }
}
} // namespace
