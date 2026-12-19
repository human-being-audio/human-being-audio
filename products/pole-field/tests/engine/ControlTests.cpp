// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The engine's shortcuts that must not change a bit: lattices stepped together, and what the control tick keeps
// from one tick to the next.
#include "control_memo.h"
#include "pf/engine.h"
#include "pf/preset.h"
#include "pole_zero.h"

#include <hba/core/test_signals.h>
#include <hba/dsp/control.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool sameBits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

std::uint32_t nextRand(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s;
}

double unit(std::uint32_t& s) { return static_cast<double>(nextRand(s) >> 8) * (1.0 / 16777216.0); }

pf::SectionSpec randomSection(std::uint32_t& s) {
    return {static_cast<float>(40.0 * std::pow(300.0, unit(s))), static_cast<float>(0.6 + 30.0 * unit(s)),
            static_cast<float>(40.0 * std::pow(300.0, unit(s))), static_cast<float>(0.6 + 20.0 * unit(s))};
}

} // namespace

TEST_CASE("Lattices stepped together play bit for bit as each stepped alone", "[engine]") {
    constexpr double osRate = 192000.0;
    std::uint32_t seed = 0x5eedu;
    for (const auto topology : {pf::Topology::serial, pf::Topology::hybrid, pf::Topology::parallel})
        for (const auto pos : {pf::DrivePos::pre, pf::DrivePos::inter, pf::DrivePos::post})
            for (const double drive : {0.0, 0.03, 0.6})
                for (const bool fm : {false, true}) {
                    CAPTURE(static_cast<int>(topology), static_cast<int>(pos), drive, fm);
                    std::array<pf::dsp::PoleZeroLattice::Coefs, 2> coefs{};
                    for (auto& channel : coefs)
                        for (auto& c : channel)
                            c = pf::dsp::PoleZeroCoefs::make(randomSection(seed), osRate);
                    auto together = std::make_unique<std::array<pf::dsp::PoleZeroLattice, 2>>();
                    auto alone = std::make_unique<std::array<pf::dsp::PoleZeroLattice, 2>>();
                    for (auto* set : {together.get(), alone.get()})
                        for (auto& lat : *set)
                            lat.prepare(osRate);
                    const std::array<double, 2> makeup{0.8, 1.3};
                    std::array<double, pf::kNumStages> mix{1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
                    for (int n = 0; n < 6000; ++n) {
                        // The last stages fade out and back in, through the bypass a faded stage takes.
                        mix[6] = 0.5 + 0.5 * std::cos(n * 0.002);
                        mix[5] = n % 3000 < 1500 ? 1.0 : 0.0;
                        double weight = 0.0;
                        for (const double m : mix)
                            weight += m;
                        const double fmScale = fm ? std::exp2(0.8 * std::sin(n * 0.05)) : 1.0;
                        const auto fold = static_cast<pf::FoldType>((n / 1500) % 4);
                        const double asym = 0.5 * unit(seed);
                        std::array<double, 2> io{2.5 * (unit(seed) - 0.5), 2.5 * (unit(seed) - 0.5)};
                        std::array<double, 2> each{};
                        for (std::size_t c = 0; c < 2; ++c)
                            each[c] = (*alone)[c].process(io[c], coefs[c], mix, weight, topology, makeup[c], drive,
                                                          asym, fold, pos, fmScale);
                        pf::dsp::PoleZeroLattice::processEach<2>({&(*together)[0], &(*together)[1]}, io,
                                                                 {&coefs[0], &coefs[1]}, makeup, mix, weight, topology,
                                                                 drive, asym, fold, pos, fmScale);
                        CAPTURE(n);
                        REQUIRE(sameBits(io[0], each[0]));
                        REQUIRE(sameBits(io[1], each[1]));
                    }
                }
}

TEST_CASE("A memo makes its value again only for an input it was not last made for, bit for bit", "[engine]") {
    pf::dsp::Memo<double> memo;
    int made = 0;
    const auto square = [&made](double x) {
        ++made;
        return x * x;
    };
    CHECK(memo.of(3.0, square) == 9.0);
    CHECK(memo.of(3.0, square) == 9.0);
    CHECK(made == 1);
    CHECK(memo.of(-0.0, square) == 0.0);
    CHECK(memo.of(0.0, square) == 0.0);
    CHECK(made == 3); // -0 and +0 are different inputs
    memo.forget();
    CHECK(memo.of(0.0, square) == 0.0);
    CHECK(made == 4);
    CHECK(memo.of(2.0, square) == 4.0);
    CHECK(made == 5);
}

TEST_CASE("A log smoother plays bit for bit as log, a one-pole step and exp, with its twin or without", "[engine]") {
    constexpr double coef = 0.017;
    std::uint32_t seed = 0xabcdu;
    pf::dsp::LogSmoother left, right;
    hba::dsp::Smoother plainLeft, plainRight;
    float l = 300.0f, r = 300.0f;
    for (int n = 0; n < 20000; ++n) {
        // Held, moving, equal between the channels and apart, as frequencies and Qs reach a tick.
        const int phase = (n / 500) % 4;
        if (phase == 1)
            l = static_cast<float>(40.0 * std::pow(300.0, unit(seed)));
        if (phase == 1 || phase == 2)
            r = phase == 1 ? l : static_cast<float>(40.0 * std::pow(300.0, unit(seed)));
        if (n % 5000 == 2500) {
            left.reset();
            right.reset();
            plainLeft.reset();
            plainRight.reset();
        }
        const float gotLeft = left.step(l, coef, nullptr);
        const float gotRight = right.step(r, coef, &left);
        const auto wantLeft = static_cast<float>(std::exp(plainLeft.step(std::log(static_cast<double>(l)), coef)));
        const auto wantRight = static_cast<float>(std::exp(plainRight.step(std::log(static_cast<double>(r)), coef)));
        CAPTURE(n, l, r);
        REQUIRE(std::bit_cast<std::uint32_t>(gotLeft) == std::bit_cast<std::uint32_t>(wantLeft));
        REQUIRE(std::bit_cast<std::uint32_t>(gotRight) == std::bit_cast<std::uint32_t>(wantRight));
    }
}

TEST_CASE("Prepared again at another rate mid-stream, the engine plays exactly as a fresh one", "[engine]") {
    std::ifstream in(std::string(PF_PRESET_DIR) + "/asym-tube-subterranean.json", std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    const auto preset = pf::parsePreset(text.str());
    REQUIRE(preset.has_value());
    const auto play = [&](pf::Engine& e, double rate, int seconds10) {
        const int frames = static_cast<int>(rate) * seconds10 / 10;
        const auto mix = hba::core::testSignal(hba::core::TestSource::mix, frames, rate, 120.0);
        std::vector<float> l(static_cast<std::size_t>(frames)), r(static_cast<std::size_t>(frames));
        for (std::size_t i = 0; i < l.size(); ++i) {
            l[i] = mix[2 * i];
            r[i] = mix[2 * i + 1];
        }
        pf::Transport t{120.0, 0.0, true};
        for (int pos = 0; pos < frames; pos += 61) {
            const int n = std::min(61, frames - pos);
            t.ppq = static_cast<double>(pos) / rate * 2.0;
            e.process(preset->params, t, l.data() + pos, r.data() + pos, n);
        }
        return std::pair{l, r};
    };
    const auto setUp = [&](pf::Engine& e, double rate, int factor) {
        e.prepare(rate, factor);
        e.setModCurves(preset->curves);
        e.setRoutes(preset->routes);
    };
    for (const auto& [rate, factor] : {std::pair{44100.0, 2}, std::pair{96000.0, 8}, std::pair{48000.0, 4}}) {
        CAPTURE(rate, factor);
        auto moved = std::make_unique<pf::Engine>();
        setUp(*moved, 48000.0, 4);
        (void)play(*moved, 48000.0, 5);
        setUp(*moved, rate, factor);
        auto fresh = std::make_unique<pf::Engine>();
        setUp(*fresh, rate, factor);
        const auto [movedL, movedR] = play(*moved, rate, 5);
        const auto [freshL, freshR] = play(*fresh, rate, 5);
        CHECK(movedL == freshL);
        CHECK(movedR == freshR);
    }
}
