// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <xd/circuit.h>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

TEST_CASE("The seven stems reconstruct one shaper and a missing input takes all its products with it",
          "[engine][truth]") {
    for (double fold : {0.0, 0.33, 1.0}) {
        for (double bias : {-1.0, 0.0, 0.87}) {
            for (double edge : {0.0, 0.5, 1.0}) {
                const xd::CurveShape curve{edge, bias, fold};
                double worst = 0;
                for (int i = 0; i < 3000; ++i) {
                    const double x = 5 * std::sin(0.037 * i), y = 3 * std::sin(0.197 * i), z = 2 * std::sin(0.527 * i);
                    const auto stems = xd::separate(curve, x, y, z);
                    double sum = 0;
                    for (double part : stems)
                        sum += part;
                    worst = std::max(worst, std::abs(sum - curve(x + y + z)));
                    const auto two = xd::separate(curve, x, 0, z);
                    worst = std::max(worst, std::abs(two[0] + two[2] + two[4] - curve(x + z)));
                    for (std::size_t absent : {1u, 3u, 5u, 6u})
                        worst = std::max(worst, std::abs(two[absent]));
                }
                REQUIRE(worst < 1.e-12);
            }
        }
    }
}

#include <hba/dsp/crossover.h>
#include <hba/dsp/probe.h>

TEST_CASE("Every band of the drawn crossover agrees with a measured LR4 split", "[engine][truth]") {
    using namespace hba::dsp;
    for (double rate : {88200., 192000., 384000.}) {
        const auto low = butterworth(177, rate), high = butterworth(2831, rate);
        for (double hz : {58., 177., 640., 2831., 5370., 17430.}) {
            const auto plotted = xd::splitResponse(hz, 177, 2831, rate);
            for (std::size_t band = 0; band < 3; ++band) {
                ThreeBandSplit split;
                const auto process = [&](double x) {
                    std::array<double, 3> b{};
                    split.process(low, high, x, b[0], b[1], b[2]);
                    return b[band];
                };
                const double actual = std::abs(probe::responseAt(process, hz, rate, 0.1, 16));
                CAPTURE(rate, hz, band);
                CHECK(std::abs(plotted[band] - actual) < 1.e-5);
            }
        }
    }
}

TEST_CASE("Every shape recombines exactly and leaves a silent band out of every link", "[engine][transfer]") {
    using P = xd::ParamId;
    auto p = xd::Params::defaults();
    for (auto id : xd::kPoints)
        p[id] = std::sin(1.3f * static_cast<float>(id));
    for (std::size_t mode = 0; mode < xd::choices::shape.size(); ++mode) {
        CAPTURE(mode);
        p[P::shape] = static_cast<float>(mode);
        for (float edge : {0.f, 1.f}) {
            p[P::edge] = edge;
            for (float bias : {-1.f, 1.f}) {
                p[P::bias] = bias;
                for (float fold : {0.f, 1.f}) {
                    p[P::fold] = fold;
                    const auto curve = xd::Circuit(p).shape;
                    CHECK(curve(0) == 0.);
                    double worst = 0;
                    bool withinPlot = true;
                    for (int n = 0; n < 1000; ++n) {
                        const double x = 16 * std::sin(n * .031), y = std::cos(n * .087), z = 2 * std::sin(n * .013);
                        const auto stems = xd::separate(curve, x, y, z);
                        double sum = 0;
                        for (const auto part : stems)
                            sum += part;
                        worst = std::max(worst, std::abs(sum - curve(x + y + z)));
                        const auto empty = xd::separate(curve, x, 0, z);
                        for (std::size_t i : {1u, 3u, 5u, 6u})
                            worst = std::max(worst, std::abs(empty[i]));
                        withinPlot = withinPlot && std::abs(curve(x)) < 1.7;
                    }
                    CHECK(withinPlot);
                    CHECK(worst < 1.e-12);
                }
            }
        }
    }
}

TEST_CASE("Draw hits every node exactly, interpolates through zero and holds at each rail", "[engine][transfer]") {
    using P = xd::ParamId;
    auto p = xd::Params::defaults();
    p[P::shape] = static_cast<float>(xd::Shape::draw);
    p[P::bias] = .71f;
    p[P::edge] = 1;
    p[P::fold] = 1;
    for (std::size_t i = 0; i < xd::kPoints.size(); ++i)
        p[xd::kPoints[i]] = (i % 2 == 0 ? .875f : -.75f);
    const auto curve = xd::Circuit(p).shape;
    CHECK(curve(-800) == p[P::point1]);
    CHECK(curve(800) == p[P::point16]);
    CHECK(curve(0) == 0);
    double previous = 0;
    for (int n = -8; n <= 8; ++n) {
        const double x = n * .125;
        const double expected = n == 0 ? 0 : p[xd::kPoints[static_cast<std::size_t>(n < 0 ? n + 8 : n + 7)]];
        REQUIRE(curve(x) == expected);
        if (n != -8)
            CHECK(curve(x - .0625) == .5 * (expected + previous));
        previous = expected;
    }
}

TEST_CASE("Factory curves reach distinct knees, polarities and rails", "[engine][transfer]") {
    using P = xd::ParamId;
    auto p = xd::Params::defaults();
    p[P::edge] = 1;
    const auto shape = [&](xd::Shape kind) {
        p[P::shape] = static_cast<float>(kind);
        return xd::Circuit(p).shape;
    };
    const auto classic = shape(xd::Shape::classic);
    CHECK(classic(-3.) == -1.);
    const auto fold = shape(xd::Shape::fiveCell);
    CHECK(fold(-3.) == 1.);
    CHECK(fold(2.) == 0.);
    const auto uneven = shape(xd::Shape::uneven);
    CHECK(uneven(3.) == 1.);
    CHECK(uneven(-3.) == -.45);
    const auto rectify = shape(xd::Shape::rectify);
    CHECK(rectify(-.5) == .5);
    CHECK(rectify(.5) == .5);
}
