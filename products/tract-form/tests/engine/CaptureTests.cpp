// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "../../engine/src/listener.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>

using namespace tf;

TEST_CASE("Sidechain distinguishes vowel position, consonants and rests at host rates") {
    for (const double sr : {32000., 44100., 48000., 96000.}) {
        CAPTURE(sr);
        Listener listener;
        auto play = [&](double f1, double f2, double air) {
            for (int i = 0; i < static_cast<int>(.16 * sr); ++i) {
                const double t = 6.28318530718 * i / sr;
                listener.push(
                    static_cast<float>(.18 * std::sin(f1 * t) + .12 * std::sin(f2 * t) + air * std::sin(6400 * t)), sr);
            }
            return listener.read();
        };
        auto ee = play(300, 2300, 0), ah = play(750, 1200, 0), sh = play(0, 0, .23), rest = play(0, 0, 0);
        CAPTURE(ee.jaw, ah.jaw, ee.tongue, ah.tongue, sh.breath, ee.breath, rest.level);
        CHECK(ah.jaw > ee.jaw + .38f);
        CHECK(ee.tongue > ah.tongue + .33f);
        CHECK(sh.breath > ee.breath + .6f);
        CHECK(ee.level > .75f);
        CHECK(rest.level < .05f);
    }
}
TEST_CASE("A take needs a whole cycle of sidechain, and recalls its four lanes") {
    Capture take;
    for (int i = 0; i < 64; ++i) {
        REQUIRE_FALSE(take.ready());
        take.record(i / 64., {i / 64.f, .9f, .25f, .8f});
    }
    REQUIRE(take.ready());
    const auto seq = take.curves();
    for (size_t i = 0; i < 4; ++i) {
        const auto expected = std::array{.5f, .9f, .25f, .8f};
        CHECK(std::abs(.5f + .5f * hba::dsp::evaluate(seq[i], .5) - expected[i]) < 1.e-5f);
    }
    take.clear();
    CHECK_FALSE(take.ready());
}
